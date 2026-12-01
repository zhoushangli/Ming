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
#include "MingEngine/Core/Object/Callable.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <cstdio>

namespace
{
class InspectorTexturePreview final : public Control
{
	MCLASS(InspectorTexturePreview, Control);

public:
	InspectorTexturePreview()
	{
		SetMouseFilter(MouseFilter::Ignore);
		SetClipContents(true);
		SetTextureFilter(TextureFilter::Nearest);
		m_metadata = MemNew<PanelContainer>();
		m_metadata->SetMouseFilter(MouseFilter::Ignore);
		AddNode(m_metadata);
		m_label = MemNew<Label>();
		m_label->SetHorizontalAlignment(HorizontalAlignment::Right);
		m_metadata->AddNode(m_label);
	}

	void SetTexture(Ref<TextureResource> const& texture)
	{
		bool const changed = m_texture != texture;
		m_texture = texture;
		if (!texture.IsValid())
		{
			return;
		}
		IntVec2 const size = texture->GetDimensions();
		char text[160];
		std::snprintf(text, sizeof(text), "%d x %d RGBA8\nNo Mipmaps\nMemory: %.2f KiB", size.x, size.y,
			static_cast<double>(texture->GetImage().IsValid() ? texture->GetImage()->GetDataSize() : 0) / 1024.0);
		bool const metadataChanged = m_label->GetText() != String(text);
		m_label->SetText(text);
		float const scale = std::max(1.f, GetThemeConstant("icon_size", "Button") / 20.f);
		SetCustomMinimumSize(Vector2(0.f, 240.f * scale));
		if (changed || metadataChanged)
		{
			QueueRedraw();
		}
	}

protected:
	static void BindMethods() {}

	void OnNotification(int notification)
	{
		switch (notification)
		{
		case Notification_Draw:
		{
			DrawRect(GetLocalRect(), GetThemeStyleBox("panel", "PanelContainer")->GetBackgroundColor());
			if (!m_texture.IsValid() || m_texture->IsEmpty())
			{
				break;
			}

			Vector2 const dimensions = static_cast<Vector2>(m_texture->GetDimensions());
			float const ratio = std::min(GetSize().x / dimensions.x, GetSize().y / dimensions.y);
			Vector2 const size = dimensions * ratio;
			Vector2 const offset = (GetSize() - size) * 0.5f;
			float const scale = std::max(1.f, GetThemeConstant("icon_size", "Button") / 20.f);
			float const cell = 8.f * scale;
			Color const dark = GetThemeStyleBox("normal", "LineEdit")->GetBackgroundColor();
			Color const light = GetThemeStyleBox("normal", "LineEdit")->GetBorderColor();
			for (int row = 0; row * cell < size.y; ++row)
			{
				for (int column = 0; column * cell < size.x; ++column)
				{
					Vector2 const start(column * cell, row * cell);
					Vector2 const end(std::min(start.x + cell, size.x), std::min(start.y + cell, size.y));
					DrawRect(AABB2(offset + start, offset + end), (row + column) % 2 == 0 ? dark : light);
				}
			}
			DrawTextureRect(m_texture, Rect2{ offset, size });
			Vector2 const metadataSize = m_metadata->GetCombinedMinimumSize();
			m_metadata->SetPosition(Vector2(std::max(0.f, GetSize().x - metadataSize.x - 4.f * scale),
				std::max(0.f, GetSize().y - metadataSize.y - 4.f * scale)));
			m_metadata->UpdateSize(Vector2(std::min(metadataSize.x, GetSize().x), metadataSize.y));
			break;
		}
		case Notification_Resized:
		case Notification_ThemeChanged:
			QueueRedraw();
			break;
		}
	}

private:
	Ref<TextureResource> m_texture;
	PanelContainer* m_metadata = nullptr;
	Label* m_label = nullptr;
};
}

void EditorInspector::BindMethods()
{
	ClassDatabase::BindMethod("OnPropertyListChanged", &EditorInspector::OnPropertyListChanged, {});
}

void EditorInspector::OnPropertyListChanged()
{
	m_propertyListChanged = true;
	if (m_propertyEdit.m_target.IsValid())
	{
		m_propertyEdit.m_invalidated = true;
	}
}

EditorInspector::EditorInspector()
{
	SetName("EditorInspector");
	SetSerializable(false);
	AddThemeChangedCallback([this]()
	{
		SetSeparation(static_cast<float>(GetThemeConstant("panel_margin", "Editor")));
	});
}

EditorInspector::~EditorInspector()
{
	ClearProperties();
}

void EditorInspector::Edit(ObjectID target, EditorUIContext const& context, ObjectID history,
	ScrollContainer* scroll, EditorInspector* parent)
{
	if (target == m_cachedObjectID && history == m_history && context.m_sceneTree == m_sceneTree)
	{
		return;
	}

	ClearProperties();
	m_context = context;
	m_sceneTree = context.m_sceneTree;
	m_history = history;
	m_scroll = scroll;
	m_parentInspector = parent;
	m_rootInspector = parent != nullptr ? parent->m_rootInspector : this;
	m_depth = parent != nullptr ? parent->m_depth + 1 : 0;
	m_cachedObjectID = target;
	m_resource = Ref<Resource>(dynamic_cast<Resource*>(GetTarget(target)));
	if (auto* object = GetTarget(target))
	{
		object->Connect("property_list_changed", Callable(this, "OnPropertyListChanged"));
		Ref<TextureResource> texture(m_resource);
		if (texture.IsValid())
		{
			auto* notice = EditorPopupUtils::AddLabel(this, "Imported image data is read-only.", "EditorStatusLabel");
			notice->SetHorizontalAlignment(HorizontalAlignment::Center);
			notice->SetClipText(true);
			auto* preview = MemNew<InspectorTexturePreview>();
			preview->SetName("TexturePreview");
			AddNode(preview);
			preview->SetTexture(texture);
			m_texturePreview = preview;
		}
		BuildInheritanceChain(object->GetClassName());
		RebuildProperties();
	}
}

void EditorInspector::Refresh()
{
	auto* object = GetTarget(m_cachedObjectID);
	if (object == nullptr)
	{
		ClearProperties();
		m_cachedObjectID = ObjectID::Invalid;
		return;
	}

	if (m_propertyListChanged)
	{
		EndPropertyEdit(false);
		m_propertyListChanged = false;
		RebuildProperties(true);
	}
	if (m_texturePreview != nullptr)
	{
		static_cast<InspectorTexturePreview*>(m_texturePreview)->SetTexture(Ref<TextureResource>(m_resource));
	}
	RefreshValues();
	FilterProperties();
	LayoutHeaders();
}

bool EditorInspector::SetFilter(std::string const& query)
{
	m_filter = query;
	return FilterProperties();
}

bool EditorInspector::ContainsObject(ObjectID target) const
{
	for (auto const* inspector = this; inspector != nullptr; inspector = inspector->m_parentInspector)
	{
		if (inspector->m_cachedObjectID == target)
		{
			return true;
		}
	}
	return false;
}

bool EditorInspector::IsResourceExpanded(std::string const& property) const
{
	auto const& states = m_rootInspector->m_expandedResources;
	auto found = states.find({ m_cachedObjectID, property });
	return found != states.end() && found->second;
}

void EditorInspector::SetResourceExpanded(std::string const& property, bool expanded)
{
	m_rootInspector->m_expandedResources[{ m_cachedObjectID, property }] = expanded;
}

void EditorInspector::EditResource(EditorInspector* child, ObjectID resource)
{
	child->Edit(resource, m_context, m_history, nullptr, this);
}

Object* EditorInspector::GetDirtyTarget() const
{
	for (auto const* inspector = this; inspector != nullptr; inspector = inspector->m_parentInspector)
	{
		auto* object = inspector->GetTarget(inspector->m_cachedObjectID);
		auto* resource = dynamic_cast<Resource*>(object);
		if (object != nullptr && (resource == nullptr || resource->GetVirtualPath().IsValid()))
		{
			return object;
		}
	}
	return nullptr;
}

void EditorInspector::LayoutHeaders()
{
	for (PropertyGroup& group : m_propertyGroups)
	{
		group.m_icon->SetTexture(GetThemeIcon(group.m_className, "EditorIcons"));
		group.m_icon->SetTint(EditorIcons::GetIconColor(group.m_className, this));
		Label*            title = group.m_title;
		Ref<FontResource> font  = title->GetFont();
		float const       textWidth =
			font.IsValid()
				? g_engine->m_textServer
					  ->GetTextLine(font->GetFontRID(), title->GetText(), static_cast<float>(title->GetFontSize()))
					  .m_width
				: 0.f;
		float const padding = static_cast<float>(GetThemeConstant("content_padding", "Editor"));
		float const inset   = GetThemeConstant("icon_size", "Button") + GetThemeConstant("spacing", "Editor") + padding;
		float const width   = std::max(inset + 1.f, (m_scroll != nullptr ? m_scroll->GetPageSize().x : GetSize().x) - padding);
		float const available = width - inset;
		title->SetCustomMinimumSize(Vector2(std::min(textWidth, available), 0.f));
		group.m_bar->SetPosition(Vector2((m_scroll != nullptr ? m_scroll->GetHorizontalScroll() : 0.f), 0.f));
		group.m_bar->UpdateSize(Vector2(width, static_cast<float>(GetThemeConstant("section_height", "Editor"))));
	}
}

void EditorInspector::OnNotification(int notification)
{
	switch (notification)
	{
	case Notification_ExitTree:
		ClearProperties();
		break;
	}
}

void EditorInspector::ClearProperties()
{
	if (auto* object = ObjectDatabase::GetInstance<Object>(m_cachedObjectID))
	{
		object->Disconnect("property_list_changed", Callable(this, "OnPropertyListChanged"));
	}
	m_propertyListChanged = false;
	EndPropertyEdit(false);
	m_cachedObjectID = ObjectID::Invalid;
	if (GetViewport() != nullptr)
	{
		GetViewport()->CancelGuiInteraction(this);
	}
	for (PropertyGroup& group : m_propertyGroups)
	{
		for (PropertyEntry& entry : group.m_properties)
		{
			delete entry.m_property;
		}
	}

	m_propertyGroups.clear();
	m_texturePreview = nullptr;
	for (auto* child : GetChildren())
	{
		child->SetName("RetiredProperties");
	}
	EditorPopupUtils::ClearContent(this);
}

void EditorInspector::BuildInheritanceChain(std::string const& className)
{
	m_inheritanceChain.clear();
	std::string current = className;
	while (true)
	{
		m_inheritanceChain.push_back(current);
		ClassInfo const* info = ClassDatabase::GetClassInfo(current);
		if (current == "Node" || current == "Resource" || info == nullptr || info->m_parentClassName.empty()
			|| info->m_parentClassName == current)
		{
			break;
		}

		current = info->m_parentClassName;
	}
}

void EditorInspector::RefreshValues()
{
	if (m_propertyEdit.m_target.IsValid() && !m_propertyEdit.m_applying)
	{
		Object* target = GetTarget(m_propertyEdit.m_target);
		if (target == nullptr
			|| target->GetProperty(m_propertyEdit.m_name) != m_propertyEdit.m_last
			|| m_propertyEdit.m_invalidated)
		{
			EndPropertyEdit(false);
		}
	}

	Object* node = GetTarget(m_cachedObjectID);
	if (node == nullptr)
	{
		return;
	}

	for (PropertyGroup& group : m_propertyGroups)
	{
		for (PropertyEntry& entry : group.m_properties)
		{
			entry.m_property->UpdateValue(node->GetProperty(entry.m_name));
		}
	}
}

void EditorInspector::CommitValue(
	std::string const& propertyName,
	ObjectID           id,
	Variant const&     value,
	Variant const*     original)
{
	Object* node = GetTarget(id);
	if (id != m_cachedObjectID || node == nullptr)
	{
		return;
	}

	Variant const oldValue = original != nullptr ? *original : node->GetPropertyState(propertyName);
	Variant const effective = node->GetProperty(propertyName);
	if ((!value.IsEmpty() && value.GetType() != effective.GetType()) || value == oldValue)
	{
		return;
	}

	node = GetTarget(id);
	if (node == nullptr)
	{
		return;
	}

	Ref<Resource> oldResource(oldValue);
	bool const changingShader = propertyName == "shader" && node->GetClassName() == "ShaderMaterial";
	std::vector<std::pair<std::string, Variant>> oldParameters;
	if (changingShader)
	{
		for (auto const& property : node->GetPropertyList())
		{
			if (property.GetSetter() == nullptr && property.HasUsage(PropertyInfo::UsageFlags::Storage))
			{
				oldParameters.emplace_back(property.m_name, node->GetPropertyState(property.m_name));
			}
		}
	}
	if (original == nullptr)
	{
		if (!node->SetProperty(propertyName, value))
		{
			return;
		}
	}
	node = GetTarget(id);
	if (node == nullptr)
	{
		return;
	}

	Variant const actual = node->GetPropertyState(propertyName);
	if (actual != oldValue && EditorNode::Get() != nullptr)
	{
		auto* editor  = EditorNode::Get();
		auto& history = editor->GetUndoRedo();
		if (history.CreateAction("Edit " + propertyName, m_history))
		{
			if (changingShader)
			{
				std::vector<std::pair<std::string, Variant>> parameters;
				for (auto const& property : node->GetPropertyList())
				{
					if (property.GetSetter() == nullptr && property.HasUsage(PropertyInfo::UsageFlags::Storage))
					{
						parameters.emplace_back(property.m_name, node->GetPropertyState(property.m_name));
					}
				}
				history.AddDoPropertyState(node, propertyName, actual, parameters);
				history.AddUndoPropertyState(node, propertyName, oldValue, oldParameters);
			}
			else
			{
				history.AddDoProperty(node, propertyName, actual);
				history.AddUndoProperty(node, propertyName, oldValue);
			}
			if (auto* dirty = dynamic_cast<Resource*>(GetDirtyTarget()))
			{
				history.AddDoMethod(editor, "MarkResourceDirty", { Variant(dirty) });
				history.AddUndoMethod(editor, "MarkResourceDirty", { Variant(dirty) });
			}
			else
			{
				history.AddDoMethod(editor, "MarkSceneDirty");
				history.AddUndoMethod(editor, "MarkSceneDirty");
			}
			history.CommitAction(false);
		}
		if (auto* dirty = dynamic_cast<Resource*>(GetDirtyTarget()))
		{
			editor->MarkResourceDirty(dirty);
		}
		else
		{
			editor->MarkSceneDirty();
		}
	}

	RefreshValues();
}

void EditorInspector::RevertProperty(std::string const& name, ObjectID id)
{
	FinishEditing();
	CommitValue(name, id, Variant());
}

void EditorInspector::RebuildProperties(bool dynamicOnly)
{
	Object* node = GetTarget(m_cachedObjectID);
	if (node == nullptr)
	{
		return;
	}

	auto const defaults = dynamicOnly ? std::unordered_map<std::string, Variant>() : ClassDatabase::GetPropertyDefaultValues(node->GetClassName());
	for (std::string const& className : m_inheritanceChain)
	{
		if (dynamicOnly && className != node->GetClassName())
		{
			continue;
		}
		std::map<std::string, bool> collapsedSections;
		PropertyGroup newGroup;
		PropertyGroup* existing = nullptr;
		if (dynamicOnly)
		{
			for (auto& candidate : m_propertyGroups)
			{
				if (candidate.m_className == className)
				{
					existing = &candidate;
					break;
				}
			}
		}
		auto& group = existing != nullptr ? *existing : newGroup;
		if (existing != nullptr)
		{
			for (auto it = group.m_properties.begin(); it != group.m_properties.end();)
			{
				if (it->m_dynamic)
				{
					delete it->m_property;
					it = group.m_properties.erase(it);
				}
				else
				{
					++it;
				}
			}
			for (auto it = group.m_sections.begin(); it != group.m_sections.end();)
			{
				if (it->m_dynamic)
				{
					collapsedSections[it->m_name] = it->m_collapsed;
					it->m_root->SetName("RetiredProperties");
					it->m_root->SetVisible(false);
					it->m_root->QueueFree();
					it = group.m_sections.erase(it);
				}
				else
				{
					++it;
				}
			}
		}
		if (!dynamicOnly)
		{
			group.m_className = className;
			auto* section     = MemNew<Control>();
			section->AddThemeChangedCallback(
				[control = section]()
				{
					control->SetCustomMinimumSize(
						Vector2(0.f, static_cast<float>(control->GetThemeConstant("section_height", "Editor"))));
				});
			this->AddNode(section);
			group.m_header = section;

			auto* header = MemNew<PanelContainer>();
			header->SetThemeTypeVariation(m_depth == 0 ? "EditorInspectorClassHeader"
				: "EditorInspectorClassHeader" + std::to_string(std::min(m_depth, 16)));
			header->AddThemeChangedCallback(
				[control = header]()
				{
					control->SetCustomMinimumSize(
						Vector2(0.f, static_cast<float>(control->GetThemeConstant("section_height", "Editor"))));
				});
			header->SetClipContents(true);
			section->AddNode(header);
			group.m_bar = header;

			auto* heading = MemNew<HBoxContainer>();
			heading->AddThemeChangedCallback(
				[control = heading]()
				{
					control->SetSeparation(static_cast<float>(control->GetThemeConstant("spacing", "Editor")));
				});
			heading->SetHorizontalSizeFlags(Size_ShrinkCenter);
			heading->SetVerticalSizeFlags(Size_ShrinkCenter);
			header->AddNode(heading);

			auto* icon = MemNew<TextureRect>();
			icon->SetTexture(GetThemeIcon(className, "EditorIcons"));
			icon->SetTint(EditorIcons::GetIconColor(className, this));
			group.m_icon = icon;
			icon->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
			icon->SetStretchMode(TextureRect::StretchMode::KeepAspectCentered);
			icon->AddThemeChangedCallback(
				[control = icon]()
				{
					control->SetCustomMinimumSize(Vector2(
						static_cast<float>(control->GetThemeConstant("icon_size", "Button")),
						static_cast<float>(control->GetThemeConstant("icon_size", "Button"))));
				});
			heading->AddNode(icon);

			auto* title = MemNew<Label>();
			title->SetText(className);
			title->SetThemeTypeVariation("EditorInspectorClassLabel");
			title->SetTextOverrunBehavior(TextOverrunBehavior::TrimCharacters);
			title->SetVerticalAlignment(VerticalAlignment::Center);
			heading->AddNode(title);
			group.m_title = title;
		}

		std::string sectionName;
		std::string sectionPrefix;
		int         sectionIndex = -1;
		auto properties = node->GetPropertyList(className, dynamicOnly);
		if (className == "Node")
		{
			if (auto* script = ClassDatabase::FindProperty("Object", "script"))
			{
				properties.emplace_back(
					Variant::Type::Empty, "", PropertyInfo::Hint::None, "", PropertyInfo::UsageFlags::Group);
				properties.push_back(*script);
			}
		}

		for (PropertyInfo const& prop : properties)
		{
			if (prop.HasUsage(PropertyInfo::UsageFlags::Group))
			{
				sectionName  = prop.m_name;
				sectionPrefix = prop.m_hintData;
				sectionIndex = -1;
				continue;
			}

			if (!prop.HasUsage(PropertyInfo::UsageFlags::Inspector))
			{
				continue;
			}

			ObjectID const    id     = m_cachedObjectID;
			MethodBind const* setter = prop.GetSetter();
			auto*             field  = InspectorProperty::Create(
				prop,
				className + "::" + prop.m_name,
				[inspectorID = GetObjectID(), id, name = prop.m_name](Variant const& value)
				{
					if (auto* inspector = ObjectDatabase::GetInstance<EditorInspector>(inspectorID))
					{
						inspector->CommitValue(name, id, value);
					}
				});
			if (field == nullptr)
			{
				continue;
			}
			field->SetDisplayPrefix(sectionPrefix);

			if (prop.m_type == Variant::Type::Color || prop.m_type == Variant::Type::Int
				|| prop.m_type == Variant::Type::Float || prop.m_type == Variant::Type::Vector2
				|| prop.m_type == Variant::Type::Vector3 || prop.m_type == Variant::Type::Vector4
				|| prop.m_type == Variant::Type::EulerAngles)
			{
				field->SetContinuousEditCallbacks(
					[this, id, field, name = prop.m_name]()
					{
						BeginPropertyEdit(name, id, field);
					},
					[this](Variant const& value)
					{
						PreviewPropertyValue(value);
					},
					[this](bool accept)
					{
						EndPropertyEdit(accept);
					});
			}

			if (!sectionName.empty() && sectionIndex < 0)
			{
				sectionIndex = static_cast<int>(group.m_sections.size());
				auto* sectionRoot = MemNew<VBoxContainer>();
				sectionRoot->SetName("InspectorGroup_" + sectionName);
				this->AddNode(sectionRoot);
				if (dynamicOnly)
				{
					for (size_t i = 0; i + 1 < m_propertyGroups.size(); ++i)
					{
						if (m_propertyGroups[i].m_className == className)
						{
							auto const& children = this->GetChildren();
							auto next = std::find(children.begin(), children.end(), m_propertyGroups[i + 1].m_header);
							this->MoveChild(sectionRoot, static_cast<int>(std::distance(children.begin(), next)));
							break;
						}
					}
				}
				Button* sectionHeading = EditorPopupUtils::AddButton(
					sectionRoot,
					sectionName,
					[this, className, sectionIndex]()
					{
						for (PropertyGroup& current : m_propertyGroups)
						{
							if (current.m_className == className)
							{
								auto& section = current.m_sections[sectionIndex];
								section.m_collapsed = !section.m_collapsed;
								break;
							}
						}

						FilterProperties();
					});
				sectionHeading->SetThemeTypeVariation("EditorGroupButton");
				sectionHeading->SetName("InspectorGroupHeading_" + sectionName);
				sectionHeading->SetHorizontalAlignment(HorizontalAlignment::Left);
				sectionHeading->SetClipText(true);
				sectionHeading->SetIcon(GetThemeIcon("ChevronDown", "EditorIcons"));
				auto* content = MemNew<MarginContainer>();
				sectionRoot->AddNode(content);
				content->AddThemeChangedCallback(
					[content, sectionHeading]()
					{
						auto style = sectionHeading->GetThemeStyleBox("normal");
						float const inset = (style.IsValid() ? style->GetContentMargin(ThemeStyleBox::Side::Left) : 0.f)
							+ sectionHeading->GetThemeConstant("icon_size", "EditorGroupButton")
							+ sectionHeading->GetThemeConstant("icon_separation", "EditorGroupButton");
						content->SetMargins(inset, 0.f, 0.f, 0.f);
					});
				auto* fields = MemNew<VBoxContainer>();
				content->AddNode(fields);
				fields->AddThemeChangedCallback(
					[fields]()
					{
						fields->SetSeparation(static_cast<float>(fields->GetThemeConstant("panel_margin", "Editor")));
					});
				group.m_sections.push_back({ sectionName, sectionRoot, sectionHeading, content, fields, collapsedSections[sectionName], setter == nullptr });
			}

			field->SetEditedObject(id);
			field->SetInspector(this);
			Variant defaultValue;
			if (setter == nullptr && node->GetPropertyDefault(prop.m_name, defaultValue))
			{
				field->SetRevertValue(defaultValue);
			}
			else if (auto found = defaults.find(prop.m_name); found != defaults.end())
			{
				field->SetRevertValue(found->second);
			}
			if (setter == nullptr)
			{
				field->SetRevertCallback(
					[this, id, name = prop.m_name]() { RevertProperty(name, id); },
					[this, id, name = prop.m_name]()
					{
						auto* target = GetTarget(id);
						return target != nullptr && !target->GetPropertyState(name).IsEmpty();
					});
			}
			field->SetValueReader(
				[this, id, name = prop.m_name]() -> Variant
				{
					Object* target = GetTarget(id);
					return target != nullptr ? target->GetProperty(name) : Variant();
				});
			auto* destination = sectionIndex >= 0 ? group.m_sections[sectionIndex].m_fields : this;
			destination->AddNode(field->GetControl());
			group.m_properties.push_back({ field, setter == nullptr, prop.m_name, sectionIndex });
		}

		if (!dynamicOnly)
		{
			m_propertyGroups.push_back(std::move(group));
		}
	}

	if (node->GetClassName() == "ShaderMaterial")
	{
		for (auto const& group : m_propertyGroups)
		{
			if (group.m_className != "ShaderMaterial")
			{
				continue;
			}
			auto shader = std::find_if(group.m_properties.begin(), group.m_properties.end(),
				[](PropertyEntry const& entry) { return entry.m_name == "shader"; });
			if (shader == group.m_properties.end())
			{
				continue;
			}
			auto const& children = GetChildren();
			auto field = std::find(children.begin(), children.end(), shader->m_property->GetControl());
			int position = static_cast<int>(std::distance(children.begin(), field)) + 1;
			for (auto const& section : group.m_sections)
			{
				if (section.m_dynamic)
				{
					MoveChild(section.m_root, position++);
				}
			}
		}
	}

	RefreshValues();
	FilterProperties();
}

bool EditorInspector::FilterProperties()
{
	auto lower = [](std::string text)
	{
		std::transform(
			text.begin(),
			text.end(),
			text.begin(),
			[](unsigned char c)
			{
				return static_cast<char>(std::tolower(c));
			});
		return text;
	};
	std::string const query = lower(m_filter);
	bool anyMatch = false;
	for (PropertyGroup& group : m_propertyGroups)
	{
		bool              any = false;
		std::vector<bool> sectionMatches(group.m_sections.size(), false);
		for (PropertyEntry& entry : group.m_properties)
		{
			PropertySection* section = entry.m_section >= 0 ? &group.m_sections[entry.m_section] : nullptr;
			bool const nestedMatches = entry.m_property->FilterNested(query);
			bool const matches = nestedMatches || query.empty()
								 || lower(entry.m_property->GetDisplayName()).find(query) != std::string::npos
								 || (section != nullptr && lower(section->m_name).find(query) != std::string::npos);
			Control* control = entry.m_property->GetControl();
			bool const visible = matches && (section == nullptr || !section->m_collapsed || !query.empty());
			if (control->IsVisibleInHierarchy() && !visible)
			{
				entry.m_property->EndEditing(LineEdit::EditEndReason::FocusLost);
			}

			control->SetVisible(matches);
			if (section != nullptr)
			{
				sectionMatches[entry.m_section] = sectionMatches[entry.m_section] || matches;
			}

			any = any || matches;
		}

		for (size_t i = 0; i < group.m_sections.size(); ++i)
		{
			PropertySection& section = group.m_sections[i];
			section.m_content->SetVisible(sectionMatches[i] && (!section.m_collapsed || !query.empty()));
			section.m_root->SetVisible(sectionMatches[i]);
			section.m_heading->SetIcon(
				GetThemeIcon(section.m_collapsed && query.empty() ? "ChevronRight" : "ChevronDown", "EditorIcons"));
		}

		group.m_header->SetVisible(any);
		anyMatch = anyMatch || any;
	}
	return anyMatch;
}

void EditorInspector::FinishEditing(LineEdit::EditEndReason reason)
{
	for (PropertyGroup& group : m_propertyGroups)
	{
		for (PropertyEntry& entry : group.m_properties)
		{
			entry.m_property->EndEditing(reason);
		}
	}

	if (GetViewport() != nullptr)
	{
		GetViewport()->CancelGuiInteraction(this);
	}
}

void EditorInspector::BeginPropertyEdit(
	std::string const& name, ObjectID id, InspectorProperty* field)
{
	EndPropertyEdit(false);
	Object* target = GetTarget(id);
	if (id != m_cachedObjectID || target == nullptr || !m_history.IsValid() || m_propertyListChanged)
	{
		field->EndEditing();
		return;
	}

	m_propertyEdit.m_target   = id;
	m_propertyEdit.m_scene    = m_history;
	m_propertyEdit.m_name     = name;
	m_propertyEdit.m_field    = field;
	m_propertyEdit.m_original = target->GetProperty(name);
	m_propertyEdit.m_originalState = target->GetPropertyState(name);
	m_propertyEdit.m_last     = m_propertyEdit.m_original;
}

void EditorInspector::PreviewPropertyValue(Variant const& value)
{
	Object* target = GetTarget(m_propertyEdit.m_target);
	if (target == nullptr || value.GetType() != m_propertyEdit.m_original.GetType()
		|| m_propertyEdit.m_target != m_cachedObjectID
		|| target->GetProperty(m_propertyEdit.m_name) != m_propertyEdit.m_last
			|| m_propertyEdit.m_invalidated)
	{
		EndPropertyEdit(false);
		return;
	}

	m_propertyEdit.m_applying = true;
	target->SetProperty(m_propertyEdit.m_name, value);
	target = GetTarget(m_propertyEdit.m_target);
	if (target != nullptr)
	{
		m_propertyEdit.m_last = target->GetProperty(m_propertyEdit.m_name);
	}

	m_propertyEdit.m_applying = false;
	RefreshValues();
}

void EditorInspector::EndPropertyEdit(bool accept)
{
	if (!m_propertyEdit.m_target.IsValid())
	{
		return;
	}

	PropertyEdit const edit = m_propertyEdit;
	m_propertyEdit          = {};
	Object* target       = GetTarget(edit.m_target);
	if (target != nullptr)
	{
		Variant const actual = target->GetProperty(edit.m_name);
		if (actual == edit.m_last)
		{
			if (accept && m_history == edit.m_scene && !edit.m_invalidated)
			{
				CommitValue(edit.m_name, edit.m_target, target->GetPropertyState(edit.m_name), &edit.m_originalState);
			}
			else
			{
				PropertyInfo property;
				if (target->FindProperty(edit.m_name, property) && property.m_type == edit.m_original.GetType())
				{
					target->SetProperty(edit.m_name, edit.m_originalState);
				}
			}
		}
	}

	edit.m_field->EndEditing();
}

Object* EditorInspector::GetTarget(ObjectID id) const
{
	Object* object = ObjectDatabase::GetInstance<Object>(id);
	if (auto* node = dynamic_cast<Node*>(object))
	{
		return !node->IsQueuedForDeletion() && node->GetSceneTree() == m_sceneTree ? node : nullptr;
	}

	return dynamic_cast<Resource*>(object);
}

