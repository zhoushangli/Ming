#pragma once

#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include "MingEngine/Core/Object/Variant.hpp"
#include "MingEngine/Scene/GUI/LineEdit.hpp"

#include <functional>
#include <string>
#include <vector>

class EditorInspector;
class VBoxContainer;
class Label;
class Button;
class EditorSpinSlider;
class OptionButton;
class ColorPickerButton;
struct EditorUIContext;

class InspectorProperty
{
public:
	using ValueChangedCallback = std::function<void(Variant const&)>;

public:
	virtual ~InspectorProperty();
	Control*                  GetControl() const;
	Variant::Type             GetType() const { return m_info.m_type; }
	std::string               GetDisplayName() const;
	void                      SetDisplayPrefix(std::string const& prefix);
	void                      SetValueReader(std::function<Variant()> reader) { m_reader = std::move(reader); }
	void                      SetInspector(EditorInspector* inspector) { m_inspector = inspector; }
	virtual bool              FilterNested(std::string const&) { return false; }
	void                      SetEditedObject(ObjectID id) { m_editedObject = id; }
	virtual void              UpdateValue(Variant const& value);
	void                      SetRevertValue(Variant const& value);
	void                      SetRevertCallback(std::function<void()> callback, std::function<bool()> available)
	{
		m_revertCallback = std::move(callback);
		m_canRevert = std::move(available);
	}
	void                      SetContinuousEditCallbacks(
		std::function<void()> started, ValueChangedCallback preview, std::function<void(bool)> ended);
	virtual void              EndEditing(LineEdit::EditEndReason reason = LineEdit::EditEndReason::Interrupted);
	bool                      CanAssignResource(VirtualPath const& path) const;
	bool                      AssignResource(VirtualPath const& path);
	bool                      Contains(Vector2 localPosition) const;
	static InspectorProperty* Create(PropertyInfo info, std::string labelId, ValueChangedCallback onValueChanged);

protected:
	InspectorProperty(PropertyInfo info, std::string labelId, ValueChangedCallback onValueChanged);
	float          GetEditorDimension(char const* name, float fallback) const;
	void           BindNumericDrag(EditorSpinSlider* spin);
	void           BuildNumeric();
	void           BuildComponents();
	void           BuildColor();
	void           BuildText(bool resource = false);
	void           BuildResource();
	virtual void   ResourcePressed();
	void           ShowResourceMenu(Control* source, Vector2 position);
	void           BuildBool();
	void           BuildEnum();
	void           EmitValueChanged(Variant const& value);
	void           SetError(std::string const& message);
	Variant        ReadValue() const;
	Variant        ReadComponent(int index) const;
	static Variant GetComponentValue(Variant const& value, int index);
	void           SetComponent(int index, Variant const& value);

protected:
	EditorInspector*         m_inspector = nullptr;
	PropertyInfo             m_info;
	std::string              m_labelId;
	std::string              m_displayPrefix;
	ValueChangedCallback     m_onValueChanged;
	std::function<Variant()> m_reader;
	Variant                  m_value;
	String                   m_editStartText;
	ObjectID                 m_rootID = ObjectID::Invalid;
	VBoxContainer*           m_root   = nullptr;
	VBoxContainer*           m_fields = nullptr;
	Label*                   m_error  = nullptr;
	Label*                   m_title  = nullptr;
	Button*                  m_revert = nullptr;
	Variant                  m_revertValue;
	std::function<void()>     m_revertCallback;
	std::function<bool()>     m_canRevert;
	LineEdit*                m_text    = nullptr;
	Button*                  m_button  = nullptr;
	OptionButton*            m_options = nullptr;
	ColorPickerButton*        m_color   = nullptr;
	std::vector<EditorSpinSlider*>    m_spins;
	ObjectID m_editedObject = ObjectID::Invalid;
	Button* m_resourceButton = nullptr;
	Button* m_resourceMenu = nullptr;
	ObjectID m_tooltipID = ObjectID::Invalid;
	Label* m_resourceHint = nullptr;
	bool m_dropHighlighted = false;
	bool m_numericDragging = false;
	Variant m_numericStart;
	Variant                   m_colorStart;
	std::function<void()>     m_editStarted;
	ValueChangedCallback      m_editPreview;
	std::function<void(bool)> m_editEnded;
};
