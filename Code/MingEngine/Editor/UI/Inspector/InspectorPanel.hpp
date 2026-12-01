#pragma once

#include "MingEngine/Core/Object/ObjectID.hpp"
#include "MingEngine/Editor/UI/EditorPanel.hpp"
#include "MingEngine/Editor/UI/Inspector/InspectorProperty.hpp"

#include <string>
#include <vector>

class EditorInspector;
class SubViewportContainer;
class MeshInstance3D;
class Label;
class PanelContainer;
class ScrollContainer;
class TextureRect;

class InspectorPanel final : public EditorPanel
{
	MCLASS(InspectorPanel, EditorPanel);

public:
	InspectorPanel();
	~InspectorPanel() override;
	void EditResource(Ref<Resource> const& resource);
	void GoBack();
	void GoForward();
	bool SaveResource();
	void SaveResourceAs();
	ObjectID GetUndoHistory() const;

	void     FinishInput(EditorUIContext& context);
	void     FinishEditing();
	Control* GetContentControl() const;

private:
	Object* GetTarget(ObjectID id) const;
	void BuildMaterialPreview();
	void OnNotification(int notification);
	void OnInitialize() override;
	void OnClose() override;
	void OnRender(EditorUIContext& context) override;

private:
	Ref<Resource>              m_resource;
	std::vector<Ref<Resource>> m_resourceHistory;
	std::vector<Ref<Resource>> m_resourceForwardHistory;
	ObjectID                   m_sceneSelection = ObjectID::Invalid;
	Control*                   m_resourceActions = nullptr;
	Control*                   m_resourceTools = nullptr;
	Button*                    m_resourceSave = nullptr;
	Button*                    m_resourceBack = nullptr;
	Button*                    m_resourceForward = nullptr;
	Control*                   m_previewHost = nullptr;
	SubViewportContainer*      m_preview = nullptr;
	MeshInstance3D*            m_previewMesh = nullptr;
	TextureRect*              m_preview2D = nullptr;

	ObjectID                   m_cachedObjectID;
	EditorInspector*           m_content    = nullptr;
	Label*                     m_empty      = nullptr;
	LineEdit*                  m_filter     = nullptr;
	ScrollContainer*           m_scroll     = nullptr;
	PanelContainer*            m_objectBar  = nullptr;
	Label*                     m_objectName = nullptr;
	TextureRect*               m_objectIcon = nullptr;
	SceneTree*                 m_sceneTree  = nullptr;
};
