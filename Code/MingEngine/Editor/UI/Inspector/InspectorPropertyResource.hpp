#pragma once

#include "MingEngine/Editor/UI/Inspector/InspectorProperty.hpp"

class PanelContainer;

class InspectorPropertyResource final : public InspectorProperty
{
public:
	InspectorPropertyResource(PropertyInfo info, std::string labelId, ValueChangedCallback changed);
	~InspectorPropertyResource() override;

	void UpdateValue(Variant const& value) override;
	void EndEditing(LineEdit::EditEndReason reason = LineEdit::EditEndReason::Interrupted) override;
	bool FilterNested(std::string const& query) override;

protected:
	void ResourcePressed() override;

private:
	void ClearSubInspector();

private:
	EditorInspector* m_subInspector = nullptr;
	PanelContainer* m_subPanel = nullptr;
	PanelContainer* m_frame = nullptr;
	PanelContainer* m_header = nullptr;
	bool m_updating = false;
};
