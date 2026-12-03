#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Core/StringUtils.hpp"

#include "MingEngine/Core/Math/MathUtils.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Scene/3D/Light3D.hpp"
#include "MingEngine/Scene/3D/Node3D.hpp"
#include "MingEngine/Scene/Core/RaycastSpace3D.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/Core/CanvasItem.hpp"
#include "MingEngine/Scene/Core/Window.hpp"
#include "MingEngine/Scene/GUI/Container.hpp"

#include <algorithm>

SceneTree::SceneTree()
{
	// raycast space should create first and delete last, so node can enter / exit it
	m_raycastSpace = MemNew<RaycastSpace3D>();

	// 1) Every SceneTree owns exactly one root Viewport.
	// 2) Entering the tree registers that Viewport with RenderServer.
	m_root = MemNew<Window>();
	m_root->SetName("Root");

	m_root->MoveToSceneTree(this);
}

SceneTree::~SceneTree()
{
	m_shuttingDown = true;
	MemDelete(m_pendingScene);
	m_pendingScene = nullptr;

	if (Node* scene = GetScene())
	{
		m_sceneID = ObjectID::Invalid;
		scene->GetParent()->DetachChildImmediately(scene);
		scene->MoveToSceneTree(nullptr);
		MemDelete(scene);
	}

	if (m_root != nullptr)
	{
		// 1) Propagate exit so instances, lights, and the Viewport unregister.
		// 2) Delete the root only after all lifecycle callbacks have completed.
		m_root->MoveToSceneTree(nullptr);
		MemDelete(m_root);
		m_root = nullptr;
	}

	if (m_raycastSpace != nullptr)
	{
		MemDelete(m_raycastSpace);
		m_raycastSpace = nullptr;
	}
}

void SceneTree::BindMethods()
{
	ClassDatabase::BindMethod("GetRoot", &SceneTree::GetRoot, {});
	ClassDatabase::BindMethod("GetScene", &SceneTree::GetScene, {});
	ClassDatabase::BindMethod("ClearScene", &SceneTree::ClearScene, {});
	ClassDatabase::BindMethod("ChangeScene", &SceneTree::ChangeScene, { "newSceneNode" });
	ClassDatabase::BindMethod("GetWorldCamera", &SceneTree::GetWorldCamera, {});
	ClassDatabase::BindMethod("GetRaycastSpace", &SceneTree::GetRaycastSpace, {});
	ClassDatabase::BindMethod("GetDeltaSeconds", &SceneTree::GetDeltaSeconds, {});
	ClassDatabase::BindMethod("GetPhysicsDeltaSeconds", &SceneTree::GetPhysicsDeltaSeconds, {});
}

void SceneTree::QueueDestroyNode(Node* node)
{
	if (node == nullptr || node->GetSceneTree() != this || node->m_data.m_isPendingDestroy)
	{
		return;
	}

	ObjectID const nodeID = node->GetObjectID();
	if (!nodeID.IsValid())
	{
		return;
	}

	node->m_data.m_isPendingDestroy = true;
	m_pendingDestroyNodes.push_back(nodeID);
}

void SceneTree::FlushPendingNode()
{
	// Flush pending scene
	if (m_pendingScene != nullptr)
	{
		Node* nextScene = m_pendingScene;
		m_pendingScene = nullptr;
		Node* previousScene = ObjectDatabase::GetInstance<Node>(m_sceneID);
		if (previousScene != nullptr && previousScene->GetSceneTree() == this)
		{
			previousScene->GetParent()->DetachChildImmediately(previousScene);
			previousScene->MoveToSceneTree(nullptr);
			MemDelete(previousScene);
		}

		m_sceneID = nextScene->GetObjectID();
		GetSceneViewport()->AddNode(nextScene);
	}

	// Flush pending destroy nodes
	std::vector<ObjectID> pendingDestroyNodes = m_pendingDestroyNodes;
	m_pendingDestroyNodes.clear();

	for (ObjectID nodeID : pendingDestroyNodes)
	{
		if (nodeID == m_sceneID)
		{
			m_sceneID = ObjectID::Invalid;
		}

		Node* node = ObjectDatabase::GetInstance<Node>(nodeID);
		if (node == nullptr || node->GetSceneTree() != this || !node->m_data.m_isPendingDestroy)
		{
			continue;
		}

		if (node->m_data.m_parent != nullptr)
		{
			node->m_data.m_parent->DetachChildImmediately(node);
		}

		node->MoveToSceneTree(nullptr);
		MemDelete(node);
	}
}

void SceneTree::QueueTransformChangedNode(ObjectID nodeID)
{
	if (!nodeID.IsValid())
	{
		return;
	}

	if (std::find(m_transformChangedNodes.begin(), m_transformChangedNodes.end(), nodeID)
		!= m_transformChangedNodes.end())
	{
		return;
	}

	m_transformChangedNodes.push_back(nodeID);
}

void SceneTree::FlushTransformChangedNodes()
{
	std::vector<ObjectID> transformChangedNodes = m_transformChangedNodes;
	m_transformChangedNodes.clear();

	for (ObjectID nodeID : transformChangedNodes)
	{
		Node3D* node3D = ObjectDatabase::GetInstance<Node3D>(nodeID);
		if (node3D != nullptr && node3D->GetSceneTree() == this)
		{
			node3D->Notification(Node3D::Notification_TransformChanged);
		}
	}
}

void SceneTree::QueueCanvasRedraw(ObjectID nodeID)
{
	if (std::find(m_pendingCanvasRedraw.begin(), m_pendingCanvasRedraw.end(), nodeID) == m_pendingCanvasRedraw.end())
	{
		m_pendingCanvasRedraw.push_back(nodeID);
	}
}

void SceneTree::CancelCanvasRedraw(ObjectID nodeID)
{
	m_pendingCanvasRedraw.erase(std::remove(m_pendingCanvasRedraw.begin(), m_pendingCanvasRedraw.end(), nodeID),
		m_pendingCanvasRedraw.end());
}

void SceneTree::FlushCanvasRedraw()
{
	std::vector<ObjectID> pending;
	pending.swap(m_pendingCanvasRedraw);
	for (ObjectID nodeID : pending)
	{
		CanvasItem* item = ObjectDatabase::GetInstance<CanvasItem>(nodeID);
		if (item != nullptr && item->GetSceneTree() == this && !item->IsQueuedForDeletion())
		{
			item->FlushRedraw();
		}
	}
}

void SceneTree::Process(float deltaSeconds)
{
	m_deltaSeconds = deltaSeconds;

	std::vector<Node*> registeredNodes = m_registeredNodes;
	for (Node* node : registeredNodes)
	{
		if (node == nullptr)
		{
			continue;
		}

		if (node->m_data.m_enableProcess)
		{
			node->Notification(Node::Notification_Process);
		}
	}

	FlushTransformChangedNodes();
	FlushContainerUpdate();
}

Node* SceneTree::GetRoot() const
{
	return m_root;
}

Node* SceneTree::GetScene() const
{
	Node* scene = ObjectDatabase::GetInstance<Node>(m_sceneID);
	return scene != nullptr && scene->GetSceneTree() == this ? scene : nullptr;
}

void SceneTree::ClearScene()
{
	m_root->CancelGuiDrag();
	MemDelete(m_pendingScene);
	m_pendingScene = nullptr;

	Node* sceneRoot = GetScene();
	if (sceneRoot == nullptr)
	{
		return;
	}

	sceneRoot->QueueFree();
}

void SceneTree::ChangeScene(Node* newSceneNode)
{
	if (newSceneNode == nullptr || newSceneNode->GetParent() != nullptr || newSceneNode->GetSceneTree() != nullptr)
	{
		ERR_PRINT("ChangeScene requires a detached scene root.");
		return;
	}

	if (m_shuttingDown)
	{
		MemDelete(newSceneNode);
		return;
	}

	if (newSceneNode == m_pendingScene)
	{
		return;
	}

	ClearScene();

	m_pendingScene = newSceneNode;
}

Camera3D* SceneTree::GetWorldCamera() const
{
	return GetSceneViewport()->GetCurrentCamera();
}

void SceneTree::SetSceneViewport(Viewport* viewport)
{
	m_sceneViewportID = viewport != nullptr ? viewport->GetObjectID() : ObjectID::Invalid;
}

Viewport* SceneTree::GetSceneViewport() const
{
	Viewport* viewport = ObjectDatabase::GetInstance<Viewport>(m_sceneViewportID);
	return viewport != nullptr && viewport->GetSceneTree() == this ? viewport : m_root;
}

float SceneTree::GetDeltaSeconds() const
{
	return m_deltaSeconds;
}

void SceneTree::QueueContainerSort(ObjectID containerID)
{
	if (!containerID.IsValid())
	{
		return;
	}

	if (std::find(m_pendingContainerUpdate.begin(), m_pendingContainerUpdate.end(), containerID)
		!= m_pendingContainerUpdate.end())
	{
		return;
	}

	m_pendingContainerUpdate.push_back(containerID);
}

void SceneTree::FlushContainerUpdate()
{
	// We do not use swap because we want all the containers to be update in one frame
	// e.g.
	// Container A
	// 	| Container B
	// 	| Container C
	// If Container A is dirty, it will also update Container B and C in this loop
	// instead of update Container B and C in the next frame
	while (m_pendingContainerUpdate.size() > 0)
	{
		ObjectID containerID = m_pendingContainerUpdate.back();
		m_pendingContainerUpdate.pop_back();

		Container* container = ObjectDatabase::GetInstance<Container>(containerID);
		if (container != nullptr && container->GetSceneTree() == this)
		{
			container->UpdateLayout();
		}
	}
}

void SceneTree::RegisterNode(Node* node)
{
	if (node == nullptr)
	{
		return;
	}

	if (std::find(m_registeredNodes.begin(), m_registeredNodes.end(), node) != m_registeredNodes.end())
	{
		return;
	}

	unsigned int const index = FindAvailableNodeIndex();
	if (index == m_registeredNodes.size())
	{
		m_registeredNodes.push_back(node);
	}
	else
	{
		m_registeredNodes[index] = node;
	}
}

void SceneTree::UnregisterNode(Node* node)
{
	if (node == nullptr)
	{
		return;
	}

	auto const foundNode = std::find(m_registeredNodes.begin(), m_registeredNodes.end(), node);
	if (foundNode != m_registeredNodes.end())
	{
		*foundNode = nullptr;
	}
}

unsigned int SceneTree::FindAvailableNodeIndex() const
{
	for (unsigned int index = 0; index < (unsigned int)m_registeredNodes.size(); ++index)
	{
		if (m_registeredNodes[index] == nullptr)
		{
			return index;
		}
	}

	return (unsigned int)m_registeredNodes.size();
}

void SceneTree::PhysicsProcess(float fixedDeltaSeconds)
{
	m_physicsDeltaSeconds = fixedDeltaSeconds;
	FlushPendingNode();

	std::vector<ObjectID> registeredNodes;
	for (Node* node : m_registeredNodes)
	{
		if (node != nullptr)
		{
			registeredNodes.push_back(node->GetObjectID());
		}
	}

	for (ObjectID nodeID : registeredNodes)
	{
		Node* node = ObjectDatabase::GetInstance<Node>(nodeID);
		if (node != nullptr && node->GetSceneTree() == this && !node->IsQueuedForDeletion()
			&& node->m_data.m_enablePhysicsProcess)
		{
			node->Notification(Node::Notification_PhysicsProcess);
		}
	}

	FlushPendingNode();
	FlushTransformChangedNodes();
}

float SceneTree::GetPhysicsDeltaSeconds() const
{
	return m_physicsDeltaSeconds;
}
