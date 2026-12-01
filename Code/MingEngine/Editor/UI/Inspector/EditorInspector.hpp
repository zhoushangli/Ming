#pragma once

#include "MingEngine/Scene/GUI/VBoxContainer.hpp"
#include "MingEngine/Editor/UI/EditorUIContext.hpp"
#include "MingEngine/Editor/UI/Inspector/InspectorProperty.hpp"

#include <map>

class ScrollContainer;
class PanelContainer;
class TextureRect;

class EditorInspector final : public VBoxContainer
{
	MCLASS(EditorInspector, VBoxContainer);

private:
	struct PropertyEdit
	{
		ObjectID           m_target = ObjectID::Invalid;
		ObjectID           m_scene  = ObjectID::Invalid;
		std::string        m_name;
		InspectorProperty* m_field  = nullptr;
		Variant            m_original;
		Variant            m_originalState;
		bool               m_invalidated = false;
		Variant            m_last;
		bool               m_applying = false;
	};

	struct PropertyEntry
	{
		InspectorProperty* m_property = nullptr;
		bool               m_dynamic = false;
		std::string        m_name;
		int                m_section  = -1;
	};

	struct PropertySection
	{
		std::string    m_name;
		VBoxContainer* m_root      = nullptr;
		Button*        m_heading   = nullptr;
		Control*       m_content   = nullptr;
		VBoxContainer* m_fields    = nullptr;
		bool           m_collapsed = false;
		bool           m_dynamic = false;
	};

	struct PropertyGroup
	{
		std::string                  m_className;
		Control*                     m_header = nullptr;
		PanelContainer*              m_bar    = nullptr;
		Label*                       m_title  = nullptr;
		TextureRect*                 m_icon   = nullptr;
		std::vector<PropertyEntry>   m_properties;
		std::vector<PropertySection> m_sections;
	};

public:
	EditorInspector();
	~EditorInspector() override;

	void Edit(ObjectID target, EditorUIContext const& context, ObjectID history,
		ScrollContainer* scroll = nullptr, EditorInspector* parent = nullptr);
	void Refresh();
	void ClearProperties();
	void FinishEditing(LineEdit::EditEndReason reason = LineEdit::EditEndReason::FocusLost);
	bool SetFilter(std::string const& query);

	ObjectID GetEditedObject() const { return m_cachedObjectID; }
	ObjectID GetUndoHistory() const { return m_history; }
	int GetDepth() const { return m_depth; }
	bool ContainsObject(ObjectID target) const;
	bool IsResourceExpanded(std::string const& property) const;
	void SetResourceExpanded(std::string const& property, bool expanded);
	void EditResource(EditorInspector* child, ObjectID resource);

protected:
	static void BindMethods();
	void OnNotification(int notification);

private:
	Object* GetTarget(ObjectID id) const;
	Object* GetDirtyTarget() const;
	void BuildInheritanceChain(std::string const& className);
	void RebuildProperties(bool dynamicOnly = false);
	void RefreshValues();
	bool FilterProperties();
	void LayoutHeaders();
	void OnPropertyListChanged();
	void BeginPropertyEdit(std::string const& name, ObjectID id, InspectorProperty* field);
	void PreviewPropertyValue(Variant const& value);
	void EndPropertyEdit(bool accept);
	void CommitValue(std::string const& propertyName, ObjectID id, Variant const& value,
		Variant const* original = nullptr);
	void RevertProperty(std::string const& name, ObjectID id);

private:
	ObjectID m_cachedObjectID = ObjectID::Invalid;
	ObjectID m_history = ObjectID::Invalid;
	EditorUIContext m_context;
	SceneTree* m_sceneTree = nullptr;
	ScrollContainer* m_scroll = nullptr;
	EditorInspector* m_parentInspector = nullptr;
	EditorInspector* m_rootInspector = this;
	Ref<Resource> m_resource;
	Control* m_texturePreview = nullptr;
	int m_depth = 0;
	std::string m_filter;
	std::map<std::pair<ObjectID, std::string>, bool> m_expandedResources;
	std::vector<std::string> m_inheritanceChain;
	std::vector<PropertyGroup> m_propertyGroups;
	PropertyEdit m_propertyEdit;
	bool m_propertyListChanged = false;
};
