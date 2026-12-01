#include "MingEngine/Editor/UI/Inspector/InspectorPanel.hpp"
#include "MingEngine/Editor/UI/Inspector/EditorInspector.hpp"

#include "MingEngine/Editor/EditorNode.hpp"
#include "MingEngine/Editor/UI/EditorUIContext.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/GUI/VBoxContainer.hpp"
#include "MingEngine/Scene/GUI/Label.hpp"
#include "MingEngine/Scene/GUI/ScrollContainer.hpp"
#include "MingEngine/Scene/GUI/HBoxContainer.hpp"
#include "MingEngine/Scene/GUI/MarginContainer.hpp"
#include "MingEngine/Scene/GUI/PanelContainer.hpp"
#include "MingEngine/Scene/GUI/TextureRect.hpp"
#include "MingEngine/Editor/UI/EditorIcons.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Editor/UI/Popup/EditorPopupUtils.hpp"
#include "MingEngine/Editor/EditorChecker.hpp"
#include "MingEngine/Editor/UI/EditorUI.hpp"
#include "MingEngine/Core/IO/ResourceLoader.hpp"
#include "MingEngine/Engine/File/FileSystem.hpp"
#include "MingEngine/Scene/GUI/SubViewportContainer.hpp"
#include "MingEngine/Scene/3D/MeshInstance3D.hpp"
#include "MingEngine/Scene/3D/Camera3D.hpp"
#include "MingEngine/Scene/3D/Light3D.hpp"
#include "MingEngine/Scene/Resource/SurfaceTool.hpp"
#include <cmath>
#include <algorithm>

InspectorPanel::InspectorPanel() : EditorPanel("Inspector")
{
}

InspectorPanel::~InspectorPanel()
{
	if (m_content != nullptr)
	{
		m_content->ClearProperties();
	}
}

void InspectorPanel::OnInitialize()
{
	auto* layout = MemNew<VBoxContainer>();
	AddNode(layout);
	layout->UpdateSize(GetSize());

	auto* toolsMargin = MemNew<MarginContainer>();
	toolsMargin->AddThemeChangedCallback(
		[control = toolsMargin]()
		{
			control->SetMargins(
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")),
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")),
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")),
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")));
		});

	auto* actions = MemNew<HBoxContainer>();
	actions->AddThemeChangedCallback([actions]()
	{
		actions->SetSeparation(static_cast<float>(actions->GetThemeConstant("spacing", "Editor")) * 0.5f);
	});
	auto* actionsMargin = MemNew<MarginContainer>();
	actionsMargin->AddThemeChangedCallback([actionsMargin]()
	{
		float const margin = static_cast<float>(actionsMargin->GetThemeConstant("panel_margin", "Editor"));
		actionsMargin->SetMargins(margin, margin, margin, margin);
	});
	actionsMargin->AddNode(actions);
	m_resourceActions = actionsMargin;
	auto* tools = MemNew<HBoxContainer>();
	tools->AddThemeChangedCallback(
		[control = tools]()
		{
			control->SetSeparation(static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")));
		});
	toolsMargin->AddNode(tools);

	m_filter = MemNew<LineEdit>();
	m_filter->SetHorizontalSizeFlags(Size_ExpandFill);
	m_filter->SetPlaceholder("Filter properties");
	m_filter->SetIcon(GetThemeIcon("Search", "EditorIcons"));
	m_filter->SetMinimumCharacterWidth(1);
	m_filter->SetTextChangedCallback(
		[this](String const&)
		{
			m_content->SetFilter(m_filter->GetText().ToUtf8());
		});
	tools->AddNode(m_filter);
	auto* resourceTools = MemNew<HBoxContainer>();
	resourceTools->AddThemeChangedCallback([resourceTools]()
	{
		resourceTools->SetSeparation(static_cast<float>(resourceTools->GetThemeConstant("spacing", "Editor")) * 0.5f);
	});
	actions->AddNode(resourceTools);
	m_resourceTools = resourceTools;
	auto* save = EditorPopupUtils::AddButton(resourceTools, "", [this]() { SaveResource(); });
	m_resourceSave = save;
	save->SetName("SaveResource");
	save->SetThemeTypeVariation("EditorInspectorAction");
	save->SetIcon(GetThemeIcon("Save", "EditorIcons"));
	save->SetTooltipText("Save Resource");

	auto* resourceMenu = EditorPopupUtils::AddButton(resourceTools, "", {});
	resourceMenu->SetName("ResourceOptions");
	resourceMenu->SetThemeTypeVariation("EditorInspectorAction");
	resourceMenu->SetIcon(GetThemeIcon("MoreVertical", "EditorIcons"));
	resourceMenu->SetTooltipText("Resource Options");
	resourceMenu->SetPressedCallback([this, resourceMenu]()
	{
		std::vector<EditorUI::MenuItem> items = { { "Save As...", [this]() { SaveResourceAs(); } } };
		items.front().m_enabled = dynamic_cast<MaterialResource*>(m_resource.Get()) != nullptr;
		EditorNode::Get()->m_editorUI->ShowMenu(
			resourceMenu, resourceMenu->GetGlobalPosition() + Vector2(0.f, resourceMenu->GetSize().y), items);
	});

	auto* spacer = MemNew<Control>();
	spacer->SetHorizontalSizeFlags(Size_ExpandFill);
	actions->AddNode(spacer);
	m_resourceBack = EditorPopupUtils::AddButton(actions, "", [this]() { GoBack(); });
	m_resourceBack->SetName("ResourceBack");
	m_resourceBack->SetThemeTypeVariation("EditorInspectorAction");
	m_resourceBack->SetIcon(GetThemeIcon("ChevronLeft", "EditorIcons"));
	m_resourceBack->SetTooltipText("Go Back");
	m_resourceForward = EditorPopupUtils::AddButton(actions, "", [this]() { GoForward(); });
	m_resourceForward->SetName("ResourceForward");
	m_resourceForward->SetThemeTypeVariation("EditorInspectorAction");
	m_resourceForward->SetIcon(GetThemeIcon("ChevronRight", "EditorIcons"));
	m_resourceForward->SetTooltipText("Go Forward");

	m_objectBar = MemNew<PanelContainer>();
	m_objectBar->SetThemeTypeVariation("EditorObjectBar");
	layout->AddNode(m_objectBar);
	layout->AddNode(actionsMargin);
	layout->AddNode(toolsMargin);
	m_previewHost = MemNew<MarginContainer>();
	m_previewHost->AddThemeChangedCallback([host = static_cast<MarginContainer*>(m_previewHost)]()
	{
		float const margin = static_cast<float>(host->GetThemeConstant("panel_margin", "Editor"));
		host->SetMargins(margin, 0.f, margin, margin);
	});
	m_previewHost->SetVisible(false);
	layout->AddNode(m_previewHost);
	auto* objectRow = MemNew<HBoxContainer>();
	objectRow->AddThemeChangedCallback(
		[control = objectRow]()
		{
			control->SetSeparation(static_cast<float>(control->GetThemeConstant("status_spacing", "Editor")) * 0.5f);
		});
	m_objectBar->AddNode(objectRow);
	m_objectIcon = MemNew<TextureRect>();
	m_objectIcon->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
	m_objectIcon->SetStretchMode(TextureRect::StretchMode::KeepAspectCentered);
	m_objectIcon->AddThemeChangedCallback(
		[control = m_objectIcon]()
		{
			control->SetCustomMinimumSize(Vector2(
				static_cast<float>(control->GetThemeConstant("icon_size", "Button")),
				static_cast<float>(control->GetThemeConstant("icon_size", "Button"))));
		});
	objectRow->AddNode(m_objectIcon);
	m_objectName = EditorPopupUtils::AddLabel(objectRow, "");
	m_objectName->SetHorizontalSizeFlags(Size_ExpandFill);
	m_objectName->SetClipText(true);
	m_objectName->SetVerticalAlignment(VerticalAlignment::Center);
	m_empty      = EditorPopupUtils::AddLabel(layout, "No object selected", "EditorStatusLabel");
	auto* scroll = MemNew<ScrollContainer>();
	scroll->SetFollowFocus(true);
	m_scroll     = scroll;
	scroll->SetVerticalSizeFlags(Size_ExpandFill);
	layout->AddNode(scroll);

	auto* contentMargin = MemNew<MarginContainer>();
	contentMargin->AddThemeChangedCallback(
		[control = contentMargin]()
		{
			control->SetMargins(
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")),
				0.f,
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")),
				static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")));
		});
	scroll->AddNode(contentMargin);

	m_content = MemNew<EditorInspector>();
	m_content->AddThemeChangedCallback(
		[control = m_content]()
		{
			control->SetSeparation(static_cast<float>(control->GetThemeConstant("panel_margin", "Editor")));
		});
	contentMargin->AddNode(m_content);
}

void InspectorPanel::OnRender(EditorUIContext& context)
{
	m_sceneTree          = context.m_sceneTree;
	ObjectID const selected = context.m_selection != nullptr ? context.m_selection->GetSelected() : ObjectID::Invalid;
	if (selected != m_sceneSelection)
	{
		FinishEditing();
		m_resource = {};
		m_resourceHistory.clear();
		m_resourceForwardHistory.clear();
		m_sceneSelection = selected;
	}

	ObjectID const id = m_resource.IsValid() ? m_resource->GetObjectID() : selected;
	Object* node = GetTarget(id);
	bool const valid = node != nullptr;
	m_cachedObjectID = valid ? id : ObjectID::Invalid;
	m_content->Edit(m_cachedObjectID, context, GetUndoHistory(), m_scroll);

	m_empty->SetVisible(!valid);
	m_objectBar->SetVisible(valid);
	m_resourceActions->SetVisible(m_resource.IsValid() || !m_resourceForwardHistory.empty());
	m_resourceTools->SetVisible(m_resource.IsValid());
	m_resourceBack->SetDisabled(m_resourceHistory.empty());
	m_resourceForward->SetDisabled(m_resourceForwardHistory.empty());
	if (valid)
	{
		String label = m_resource.IsValid() ? m_resource->GetName() : static_cast<Node*>(node)->GetName();
		if (m_resource.IsValid() && EditorNode::Get()->GetChecker()->IsResourceDirty(m_resource->GetVirtualPath()))
		{
			label = label + String(" *");
		}

		bool const texture = dynamic_cast<TextureResource*>(m_resource.Get()) != nullptr;
		if (texture)
		{
			VirtualPath const& path = m_resource->GetSourceFilePath().IsValid() ? m_resource->GetSourceFilePath() : m_resource->GetVirtualPath();
			label = path.GetFileName();
		}
		m_objectName->SetText(label);
		m_objectIcon->SetTexture(GetThemeIcon(texture ? "Texture2D" : node->GetClassName(), "EditorIcons"));
		m_objectIcon->SetTint(EditorIcons::GetIconColor(node->GetClassName(), this));
	}

	m_resourceSave->SetDisabled(dynamic_cast<TextureResource*>(m_resource.Get()) != nullptr);
	BuildMaterialPreview();
	m_content->Refresh();
	m_content->SetFilter(m_filter->GetText().ToUtf8());
}

void InspectorPanel::FinishInput(EditorUIContext& context)
{
	ObjectID const selected = m_resource.IsValid() ? m_resource->GetObjectID()
		: context.m_selection != nullptr ? context.m_selection->GetSelected() : ObjectID::Invalid;
	Object* node = GetTarget(m_cachedObjectID);
	if (selected != m_cachedObjectID || node == nullptr)
	{
		m_content->Edit(ObjectID::Invalid, context, GetUndoHistory(), m_scroll);
		m_cachedObjectID = ObjectID::Invalid;
	}
}

void InspectorPanel::FinishEditing()
{
	if (m_content != nullptr)
	{
		m_content->FinishEditing();
	}
}

void InspectorPanel::OnClose()
{
	FinishEditing();
	if (GetViewport() != nullptr)
	{
		GetViewport()->CancelGuiInteraction(this);
	}
}

Control* InspectorPanel::GetContentControl() const
{
	return m_content;
}

Object* InspectorPanel::GetTarget(ObjectID id) const
{
	Object* object = ObjectDatabase::GetInstance<Object>(id);
	if (auto* node = dynamic_cast<Node*>(object))
	{
		return !node->IsQueuedForDeletion() && node->GetSceneTree() == m_sceneTree ? node : nullptr;
	}

	return dynamic_cast<Resource*>(object);
}

ObjectID InspectorPanel::GetUndoHistory() const
{
	if (m_resource.IsValid())
	{
		return m_resource->GetObjectID();
	}

	Node* scene = m_sceneTree != nullptr ? m_sceneTree->GetScene() : nullptr;
	return scene != nullptr ? scene->GetObjectID() : ObjectID::Invalid;
}

void InspectorPanel::EditResource(Ref<Resource> const& resource)
{
	if (!resource.IsValid() || resource == m_resource)
	{
		return;
	}

	if (!resource->GetVirtualPath().HasExtension(".tres") && dynamic_cast<TextureResource*>(resource.Get()) == nullptr)
	{
		VirtualPath const& path = resource->GetSourceFilePath().IsValid() ? resource->GetSourceFilePath() : resource->GetVirtualPath();
		if (path.IsValid())
		{
			auto& files = EditorNode::Get()->m_editorUI->GetPanel<FileSystemPanel>();
			files.NavigateTo(path.GetParent());
			files.SelectPath(path);
		}

		return;
	}

	FinishEditing();
	if (m_content != nullptr)
	{
		m_content->ClearProperties();
	}
	m_resourceHistory.push_back(m_resource);
	m_resourceForwardHistory.clear();
	m_resource = resource;
	m_sceneSelection = EditorNode::Get()->GetSelection().GetSelected();
	m_cachedObjectID = ObjectID::Invalid;
}

void InspectorPanel::GoBack()
{
	if (m_resourceHistory.empty())
	{
		return;
	}

	FinishEditing();
	if (m_content != nullptr)
	{
		m_content->ClearProperties();
	}
	m_resourceForwardHistory.push_back(m_resource);
	m_resource = m_resourceHistory.back();
	m_resourceHistory.pop_back();
	m_cachedObjectID = ObjectID::Invalid;
}

void InspectorPanel::GoForward()
{
	if (m_resourceForwardHistory.empty())
	{
		return;
	}

	FinishEditing();
	if (m_content != nullptr)
	{
		m_content->ClearProperties();
	}
	m_resourceHistory.push_back(m_resource);
	m_resource = m_resourceForwardHistory.back();
	m_resourceForwardHistory.pop_back();
	m_cachedObjectID = ObjectID::Invalid;
}

bool InspectorPanel::SaveResource()
{
	FinishEditing();
	if (!m_resource.IsValid())
	{
		return EditorNode::Get()->SaveScene();
	}
	if (dynamic_cast<TextureResource*>(m_resource.Get()) != nullptr)
	{
		return false;
	}

	bool const saved = EditorNode::Get()->GetChecker()->SaveResource(m_resource);
	if (!saved)
	{
		EditorNode::Get()->m_editorUI->Warning("Save Resource Failed", m_resource->GetVirtualPath().GetString());
	}

	return saved;
}

void InspectorPanel::SaveResourceAs()
{
	FinishEditing();
	Ref<MaterialResource> material(m_resource);
	if (material.IsValid())
	{
		EditorNode::Get()->m_editorUI->SaveMaterialAs(material, [this](VirtualPath const& path)
		{
			EditResource(ResourceLoader::Load(path));
		});
	}
	else if (!m_resource.IsValid())
	{
		EditorNode::Get()->RequestSaveSceneAs();
	}
}

void InspectorPanel::BuildMaterialPreview()
{
	Ref<MaterialResource> material(m_resource);
	bool canvas = dynamic_cast<StandardMaterial2D*>(material.Get()) != nullptr;
	if (m_preview != nullptr && (m_preview2D != nullptr) != canvas)
	{
		m_preview->QueueFree();
		m_preview = nullptr;
		m_previewMesh = nullptr;
		m_preview2D = nullptr;
	}
	m_previewHost->SetVisible(material.IsValid());
	if (!material.IsValid())
	{
		if (m_preview != nullptr)
		{
			m_preview->QueueFree();
			m_preview = nullptr;
			m_previewMesh = nullptr;
			m_preview2D = nullptr;
		}

		return;
	}

	if (m_preview == nullptr)
	{
		m_preview = MemNew<SubViewportContainer>();
		m_preview->SetName("MaterialPreview");
		m_preview->SetCustomMinimumSize(Vector2(0.f, 180.f));
		auto samplingMaterial = CreateRef<StandardMaterial2D>();
		samplingMaterial->SetTextureFilter(TextureFilter::Linear);
		m_preview->SetMaterial(samplingMaterial);
		m_previewHost->AddNode(m_preview);
	}

	if (canvas)
	{
		if (m_preview2D == nullptr)
		{
			m_preview2D = MemNew<TextureRect>();
			m_preview2D->SetName("MaterialPreview2D");
			auto image = CreateRef<Image>();
			image->LoadFromRGBA8(IntVec2(2, 2), {
				255, 255, 255, 255, 60, 100, 200, 255,
				60, 100, 200, 255, 255, 255, 255, 255 });
			auto texture = CreateRef<TextureResource>();
			texture->m_image = image;
			texture->InitGPUResources();
			m_preview2D->SetTexture(texture);
			m_preview2D->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
			m_preview2D->UpdateSize(Vector2(128.f, 128.f));
			m_preview2D->SetPosition(Vector2(16.f, 16.f));
			m_preview->GetSubViewport()->AddNode(m_preview2D);
		}
		m_preview2D->SetMaterial(material);
		return;
	}

	if (m_previewMesh == nullptr)
	{
		SubViewport* viewport = m_preview->GetSubViewport();
		auto* camera = MemNew<Camera3D>();
		camera->SetLocalPosition(Vector3(3.f, 0.f, 0.f));
		camera->SetLocalOrientation(EulerAngles(180.f, 0.f, 0.f));
		viewport->AddNode(camera);
		camera->SetCurrent();
		auto* light = MemNew<DirectionalLight3D>();
		light->SetLocalOrientation(EulerAngles(150.f, 35.f, 0.f));
		viewport->AddNode(light);

		Ref<SurfaceTool> surface = CreateRef<SurfaceTool>();
		constexpr int rings = 16;
		constexpr int sectors = 24;
		constexpr float pi = 3.14159265358979323846f;
		auto vertex = [&](int ring, int sector)
		{
			float const v = static_cast<float>(ring) / rings;
			float const u = static_cast<float>(sector) / sectors;
			float const latitude = v * pi;
			float const longitude = u * 2.f * pi;
			Vector3 position(std::sin(latitude) * std::cos(longitude), std::sin(latitude) * std::sin(longitude), std::cos(latitude));
			surface->SetNormal(position);
			surface->SetUV(Vector2(u, v));
			surface->AddVertex(position);
		};
		for (int ring = 0; ring < rings; ++ring)
		{
			for (int sector = 0; sector < sectors; ++sector)
			{
				vertex(ring, sector);
				vertex(ring + 1, sector);
				vertex(ring + 1, sector + 1);
				vertex(ring, sector);
				vertex(ring + 1, sector + 1);
				vertex(ring, sector + 1);
			}
		}

		surface->Index();
		surface->GenerateTangents();
		m_previewMesh = MemNew<MeshInstance3D>();
		m_previewMesh->SetMeshResource(surface->CreateMeshResource());
		viewport->AddNode(m_previewMesh);
	}

	m_previewMesh->SetMaterialOverride(material);
}

void InspectorPanel::OnNotification(int notification)
{
	switch (notification)
	{
	case Notification_ExitTree:
		if (m_content != nullptr)
		{
			m_content->ClearProperties();
		}
		break;
	}
}
