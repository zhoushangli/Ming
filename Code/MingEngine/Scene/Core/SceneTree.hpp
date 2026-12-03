#pragma once

#include "MingEngine/Scene/3D/Camera3D.hpp"
#include "MingEngine/Scene/Core/Node.hpp"

#include <string>
#include <vector>

class Viewport;
class RaycastSpace3D;

class SceneTree : public Object
{
	MCLASS(SceneTree, Object);
	friend class Node;

public:
	SceneTree();
	~SceneTree() override;

	// Deferred destruction:
	// 1) Nodes request destruction through QueueDestroyNode while they are in this tree.
	// 2) FlushPendingNode detaches, exits, and deletes queued nodes at a controlled point.
	// 3) The root SceneTree cannot be queued for destruction.
	void QueueDestroyNode(Node* node);
	void FlushPendingNode();
	void QueueTransformChangedNode(ObjectID nodeID);
	void FlushTransformChangedNodes();
	void QueueCanvasRedraw(ObjectID nodeID);
	void CancelCanvasRedraw(ObjectID nodeID);
	void FlushCanvasRedraw();

	void      Process(float deltaSeconds);
	void      PhysicsProcess(float fixedDeltaSeconds);
	
	Node*     GetRoot() const;
	Node*     GetScene() const;
	void      ClearScene();
	void      ChangeScene(Node* newSceneNode);
	void      SetSceneViewport(Viewport* viewport);
	Viewport* GetSceneViewport() const;

	void      SetUICamera(Camera3D* camera);
	Camera3D* GetWorldCamera() const;
	Camera3D* GetUICamera() const;

	RaycastSpace3D* GetRaycastSpace() const { return m_raycastSpace; }

	float GetDeltaSeconds() const;
	float GetPhysicsDeltaSeconds() const;

	void QueueContainerSort(ObjectID containerID);
	void FlushContainerUpdate();

protected:
	static void BindMethods();

	void         RegisterNode(Node* node);
	void         UnregisterNode(Node* node);
	unsigned int FindAvailableNodeIndex() const;

protected:
	std::vector<ObjectID> m_pendingDestroyNodes;
	std::vector<ObjectID> m_transformChangedNodes;
	std::vector<ObjectID> m_pendingContainerUpdate;
	std::vector<ObjectID> m_pendingCanvasRedraw;

	std::vector<Node*> m_registeredNodes;

	// tree -> root -> scene node
	// Scene also need pending, because the old scene needs pending to destroy safely
	Viewport* m_root            = nullptr;
	ObjectID  m_sceneID         = ObjectID::Invalid;
	ObjectID  m_sceneViewportID = ObjectID::Invalid;
	Node*     m_pendingScene    = nullptr;
	bool      m_shuttingDown    = false;

	// Raycast space is a helping class to manage raycast objects
	// and perform raycasting in the scene.
	RaycastSpace3D* m_raycastSpace = nullptr;

	float m_deltaSeconds = 0.f;
	float m_physicsDeltaSeconds = 0.f;
};
