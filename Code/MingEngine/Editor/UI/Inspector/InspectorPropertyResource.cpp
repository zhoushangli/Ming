#include "MingEngine/Editor/UI/Inspector/InspectorPropertyResource.hpp"

#include "MingEngine/Editor/UI/Inspector/EditorInspector.hpp"
#include "MingEngine/Scene/GUI/PanelContainer.hpp"
#include "MingEngine/Scene/GUI/VBoxContainer.hpp"

#include "MingEngine/Scene/GUI/Button.hpp"

#include <algorithm>

InspectorPropertyResource::InspectorPropertyResource(PropertyInfo info, std::string labelId, ValueChangedCallback changed)
	: InspectorProperty(std::move(info), std::move(labelId), std::move(changed))
{
	BuildText(true);
	m_frame = MemNew<PanelContainer>();
	m_frame->SetName(m_info.m_name);
	m_frame->SetSerializable(false);
	m_frame->SetThemeSource(m_root->GetThemeSource());
	m_frame->AddNode(m_root);
	m_rootID = m_frame->GetObjectID();
	m_root->AddThemeChangedCallback([control = m_root]()
	{
		auto* frame = dynamic_cast<Control*>(control->GetParent());
		bool const joined = frame != nullptr && frame->GetThemeTypeVariation().find("EditorResourceFrame") == 0;
		control->SetSeparation(joined ? 0.f
			: static_cast<float>(control->GetThemeConstant("status_spacing", "Editor")) * 0.25f);
	});
	auto* row = m_root->GetChildren().front();
	m_header = MemNew<PanelContainer>();
	m_header->SetName("ResourceHeader");
	m_root->AddNode(m_header);
	m_header->AddNode(row);
	m_root->MoveChild(m_header, 0);
	m_frame->SetThemeTypeVariation("EditorResourceCollapsed");
	m_header->SetThemeTypeVariation("EditorResourceCollapsed");
}

InspectorPropertyResource::~InspectorPropertyResource()
{
	ClearSubInspector();
}

void InspectorPropertyResource::ResourcePressed()
{
	if (m_info.m_name == "script" || m_inspector == nullptr)
	{
		InspectorProperty::ResourcePressed();
		return;
	}

	Ref<Resource> resource(ReadValue());
	if (!resource.IsValid())
	{
		return;
	}

	bool const expanded = !m_inspector->IsResourceExpanded(m_info.m_name);
	if (!expanded && m_subInspector != nullptr)
	{
		m_subInspector->FinishEditing();
	}
	m_inspector->SetResourceExpanded(m_info.m_name, expanded);
	UpdateValue(ReadValue());
}

void InspectorPropertyResource::ClearSubInspector()
{
	if (m_subInspector == nullptr)
	{
		return;
	}

	m_subInspector->ClearProperties();
	m_subInspector = nullptr;
	m_subPanel->SetVisible(false);
	m_subPanel->SetName("RetiredSubInspector");
	m_subPanel->QueueFree();
	m_subPanel = nullptr;
}

void InspectorPropertyResource::UpdateValue(Variant const& value)
{
	InspectorProperty::UpdateValue(value);
	if (m_updating || m_info.m_name == "script" || m_inspector == nullptr || GetControl() == nullptr)
	{
		return;
	}

	m_updating = true;
	Ref<Resource> resource(value);
	bool const expanded = resource.IsValid() && m_inspector->IsResourceExpanded(m_info.m_name);
	bool const recursive = resource.IsValid() && m_inspector->ContainsObject(resource->GetObjectID());
	if (m_subInspector != nullptr && (!expanded || recursive || m_subInspector->GetEditedObject() != resource->GetObjectID()))
	{
		ClearSubInspector();
	}

	m_resourceButton->SetToggleMode(resource.IsValid());
	m_resourceButton->SetPressedNoSignal(expanded);
	SetError(expanded && recursive ? "Circular resource reference" : "");
	m_resourceButton->SetTooltipText(recursive ? "Circular resource reference" : expanded ? "Collapse resource" : "Expand resource");
	if (expanded && !recursive)
	{
		if (m_subInspector == nullptr)
		{
			int const level = std::min(m_inspector->GetDepth() + 1, 16);
			m_subPanel = MemNew<PanelContainer>();
			m_subPanel->SetName("SubInspectorPanel");
			m_subPanel->SetThemeTypeVariation("EditorSubInspector" + std::to_string(level));
			m_root->AddNode(m_subPanel);
			m_subInspector = MemNew<EditorInspector>();
			m_subPanel->AddNode(m_subInspector);
			m_inspector->EditResource(m_subInspector, resource->GetObjectID());
		}
		m_subInspector->Refresh();
	}

	bool const joined = m_subInspector != nullptr;
	std::string const suffix = std::to_string(std::min(m_inspector->GetDepth() + 1, 16));
	m_frame->SetThemeTypeVariation(joined ? "EditorResourceFrame" + suffix : "EditorResourceCollapsed");
	m_header->SetThemeTypeVariation(joined ? "EditorResourceHeader" + suffix : "EditorResourceCollapsed");
	if (auto* valueArea = dynamic_cast<Control*>(m_fields->GetParent()))
	{
		valueArea->SetThemeTypeVariation(joined ? "EditorResourceValue" : "EditorPropertyValue");
	}
	m_root->SetSeparation(joined ? 0.f
		: static_cast<float>(m_root->GetThemeConstant("status_spacing", "Editor")) * 0.25f);
	m_resourceButton->SetThemeTypeVariation(expanded
		? "EditorResourceExpanded" + std::to_string(std::min(m_inspector->GetDepth() + 1, 16)) : "EditorScriptButton");
	m_updating = false;
}

void InspectorPropertyResource::EndEditing(LineEdit::EditEndReason reason)
{
	InspectorProperty::EndEditing(reason);
	if (m_subInspector != nullptr)
	{
		m_subInspector->FinishEditing(reason);
	}
}

bool InspectorPropertyResource::FilterNested(std::string const& query)
{
	return m_subInspector != nullptr && m_subInspector->SetFilter(query);
}
