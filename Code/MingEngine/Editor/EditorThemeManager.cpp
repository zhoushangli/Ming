#include "MingEngine/Editor/EditorThemeManager.hpp"
#include "MingEngine/Scene/GUI/DefaultTheme.hpp"
#include "MingEngine/Editor/UI/EditorIcons.hpp"
#include "MingEngine/Editor/BuiltinIcons.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include "MingEngine/Editor/UI/JetBrainsMonoFont.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <fstream>
#include <cstdlib>
#include "ThirdParty/nlohmann/json.hpp"

Ref<Theme> EditorThemeManager::CreateTheme()
{
	constexpr int   controlHeight        = 24;
	constexpr int   iconSize             = 20;
	constexpr int   compactSpacing       = 5;
	constexpr int   iconSeparation       = 8;
	constexpr float contentPadding       = 10.f;
	constexpr float fieldPadding         = 7.5f;
	constexpr float fieldVerticalPadding = 3.75f;

	auto        theme = CreateRef<Theme>();
	Color const background(25.f / 255.f, 24.f / 255.f, 23.f / 255.f);
	Color const panel(36.f / 255.f, 35.f / 255.f, 33.f / 255.f);
	Color const elevated(44.f / 255.f, 42.f / 255.f, 39.f / 255.f);
	Color const field(29.f / 255.f, 28.f / 255.f, 26.f / 255.f);
	Color const border(57.f / 255.f, 54.f / 255.f, 49.f / 255.f);
	Color const strong(81.f / 255.f, 74.f / 255.f, 64.f / 255.f);
	Color const text(222.f / 255.f, 217.f / 255.f, 208.f / 255.f);
	Color const muted(164.f / 255.f, 158.f / 255.f, 147.f / 255.f);
	Color const dim(127.f / 255.f, 121.f / 255.f, 110.f / 255.f);
	Color const accent(211.f / 255.f, 173.f / 255.f, 114.f / 255.f);
	Color const tint(60.f / 255.f, 51.f / 255.f, 38.f / 255.f);
	// Create independent mutable boxes so editing one state does not change another state.
	// e.g. Changing LineEdit normal margins leaves its hover resource unchanged.
	auto box = [](Color const& fill, Color const& edge, float width, float horizontal, float vertical)
	{
		auto style = CreateRef<ThemeStyleBox>();
		style->SetBackgroundColor(fill);
		style->SetBorderColor(edge);
		for (int side = 0; side < 4; ++side)
		{
			style->SetBorderWidth(static_cast<ThemeStyleBox::Side>(side), width);
			style->SetContentMargin(static_cast<ThemeStyleBox::Side>(side), side % 2 == 0 ? horizontal : vertical);
		}

		return style;
	};

	theme->SetDefaultFont(FontResource::CreateDefault(true));
	theme->SetDefaultFontSize(14);
	theme->SetColor("font_color", "Control", text);
	// StyleBox margins inset contents; container separation only spaces siblings.
	// e.g. A PanelContainer already reserves its StyleBox padding around a VBoxContainer.
	theme->SetConstant("line_spacing", "Label", 0);
	theme->SetConstant("separation", "BoxContainer", 0);
	for (char const* margin : { "margin_left", "margin_top", "margin_right", "margin_bottom" })
	{
		theme->SetConstant(margin, "MarginContainer", 0);
	}

	theme->SetConstant("minimum_height", "Button", controlHeight);
	theme->SetConstant("minimum_height", "ProgressBar", 12);
	theme->SetStyleBox("background", "ProgressBar", box(field, border, 1.f, 1.f, 1.f));
	theme->SetStyleBox("fill", "ProgressBar", box(accent, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetConstant("build_popup_width", "Editor", 420);
	theme->SetStyleBox(
		"normal",
		"Button",
		box(elevated, border, 1.f, contentPadding, static_cast<float>(compactSpacing)));
	theme->SetStyleBox("hover", "Button", box(strong, strong, 1.f, contentPadding, static_cast<float>(compactSpacing)));
	theme->SetStyleBox("pressed", "Button", box(tint, strong, 1.f, contentPadding, static_cast<float>(compactSpacing)));
	theme->SetStyleBox(
		"hover_pressed",
		"Button",
		box(tint, accent, 1.f, contentPadding, static_cast<float>(compactSpacing)));
	theme->SetStyleBox(
		"disabled",
		"Button",
		box(Color::Transparent, Color::Transparent, 0.f, contentPadding, static_cast<float>(compactSpacing)));
	theme->SetStyleBox("focus", "Button", box(Color::Transparent, accent, 1.f, 0.f, 0.f));

	theme->SetConstant("arrow_size", "OptionButton", 8);
	theme->SetConstant("arrow_margin", "OptionButton", 6);
	theme->SetConstant("radio_size", "OptionButton", 12);
	theme->SetConstant("radio_margin", "OptionButton", 6);
	theme->SetConstant("popup_max_height", "OptionButton", 240);
	theme->SetTypeVariation("OptionButtonPopup", "PanelContainer");
	auto optionPopup = box(panel, border, 1.f, 4.f, 4.f);
	optionPopup->SetCornerRadiusAll(ThemeRadii::Small);
	theme->SetStyleBox("panel", "OptionButtonPopup", optionPopup);
	theme->SetTypeVariation("OptionButtonItem", "Button");
	theme->SetConstant("minimum_height", "OptionButtonItem", controlHeight);
	for (char const* state : { "normal", "hover", "pressed", "hover_pressed", "disabled" })
	{
		bool const active = std::string(state) == "hover" || std::string(state) == "pressed" || std::string(state) == "hover_pressed";
		auto item = box(active ? tint : Color::Transparent, Color::Transparent, 0.f, 6.f, 2.f);
		item->SetContentMargin(ThemeStyleBox::Side::Left, 24.f);
		theme->SetStyleBox(state, "OptionButtonItem", item);
	}
	theme->SetStyleBox("focus", "OptionButtonItem", box(Color::Transparent, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetColor("font_pressed_color", "OptionButtonItem", text);
	theme->SetColor("font_hover_pressed_color", "OptionButtonItem", text);
	auto checked = box(text, accent, 3.f, 0.f, 0.f);
	checked->SetCornerRadiusAll(6.f);
	theme->SetStyleBox("checked", "OptionButtonRadio", checked);
	auto unchecked = box(strong, Color::Transparent, 0.f, 0.f, 0.f);
	unchecked->SetCornerRadiusAll(6.f);
	theme->SetStyleBox("unchecked", "OptionButtonRadio", unchecked);
	theme->SetTypeVariation("EditorScriptButton", "Button");
	theme->SetStyleBox("normal", "EditorScriptButton", box(field, border, 1.f, 4.f, 2.5f));
	theme->SetStyleBox("hover", "EditorScriptButton", box(elevated, accent, 1.f, 4.f, 2.5f));
	theme->SetStyleBox("pressed", "EditorScriptButton", box(tint, accent, 1.f, 4.f, 2.5f));
	theme->SetStyleBox("hover_pressed", "EditorScriptButton", box(tint, accent, 1.f, 4.f, 2.5f));
	theme->SetStyleBox("disabled", "EditorScriptButton", box(field, border, 1.f, 4.f, 2.5f));
	theme->SetTypeVariation("EditorPropertyValue", "PanelContainer");
	theme->SetStyleBox("panel", "EditorPropertyValue", box(field, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorPropertyEdit", "LineEdit");
	theme->SetTypeVariation("EditorPropertyButton", "Button");
	theme->SetTypeVariation("EditorPropertyOption", "OptionButton");
	for (char const* type : { "EditorScriptButton", "EditorPropertyEdit", "EditorPropertyButton", "EditorPropertyOption" })
	{
		for (char const* state : { "normal", "read_only", "disabled" })
		{
			theme->SetStyleBox(state, type, box(Color::Transparent, Color::Transparent, 0.f, 4.f, 2.5f));
		}
	}
	for (char const* type : { "EditorScriptAction", "EditorScriptMenu" })
	{
		theme->SetTypeVariation(type, "Button");
		theme->SetConstant("icon_size", type, std::string(type) == "EditorScriptMenu" ? 8 : 16);
		theme->SetStyleBox("normal", type, box(Color::Transparent, Color::Transparent, 0.f, 3.f, 0.f));
		theme->SetStyleBox("hover", type, box(elevated, Color::Transparent, 0.f, 3.f, 0.f));
		theme->SetStyleBox("pressed", type, box(tint, Color::Transparent, 0.f, 3.f, 0.f));
		theme->SetStyleBox("hover_pressed", type, box(tint, Color::Transparent, 0.f, 3.f, 0.f));
		theme->SetStyleBox("disabled", type, box(Color::Transparent, Color::Transparent, 0.f, 3.f, 0.f));
	}
	theme->SetStyleBox("pressed", "EditorPropertyButton", box(Color::Transparent, Color::Transparent, 0.f, 4.f, 2.5f));
	theme->SetStyleBox("hover_pressed", "EditorPropertyButton", box(elevated, Color::Transparent, 0.f, 4.f, 2.5f));
	theme->SetColor("font_pressed_color", "EditorPropertyButton", text);
	theme->SetColor("font_hover_pressed_color", "EditorPropertyButton", text);
	theme->SetColor("checkbox_checked_color", "EditorPropertyButton", accent);
	theme->SetColor("checkbox_unchecked_color", "EditorPropertyButton", strong);
	theme->SetColor("font_hover_color", "Button", text);
	theme->SetColor("font_pressed_color", "Button", accent);
	theme->SetColor("font_hover_pressed_color", "Button", accent);
	theme->SetColor("font_disabled_color", "Button", dim);

	theme->SetConstant("minimum_height", "LineEdit", controlHeight);
	theme->SetConstant("caret_width", "LineEdit", 1);
	theme->SetColor("font_read_only_color", "LineEdit", muted);
	theme->SetColor("font_disabled_color", "LineEdit", dim);
	theme->SetColor("font_placeholder_color", "LineEdit", dim);
	theme->SetColor("selection_color", "LineEdit", tint);
	theme->SetColor("caret_color", "LineEdit", accent);
	theme->SetStyleBox("normal", "LineEdit", box(field, Color::Transparent, 1.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("hover", "LineEdit", box(field, strong, 1.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("read_only", "LineEdit", box(panel, border, 1.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("disabled", "LineEdit", box(field, border, 1.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("focus", "LineEdit", box(Color::Transparent, accent, 1.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorVectorField", "PanelContainer");
	theme->SetStyleBox("panel", "EditorVectorField", box(field, Color::Transparent, 0.f, 3.f, 0.f));
	theme->SetTypeVariation("EditorVectorEdit", "LineEdit");
	for (char const* state : { "normal", "hover", "read_only", "disabled" })
	{
		theme->SetStyleBox(state, "EditorVectorEdit", box(Color::Transparent, Color::Transparent, 0.f, 0.f, fieldVerticalPadding));
	}
	theme->SetColor("property_color_x", "Editor", Color(224.f / 255.f, 97.f / 255.f, 120.f / 255.f));
	theme->SetColor("property_color_y", "Editor", Color(194.f / 255.f, 237.f / 255.f, 102.f / 255.f));
	theme->SetColor("property_color_z", "Editor", Color(107.f / 255.f, 171.f / 255.f, 245.f / 255.f));

	theme->SetConstant("row_height", "Tree", controlHeight);
	theme->SetConstant("indent", "Tree", 18);
	theme->SetConstant("icon_size", "Tree", iconSize);
	theme->SetConstant("fold_size", "Tree", 15);
	theme->SetConstant("icon_separation", "Tree", compactSpacing);
	theme->SetColor("font_selected_color", "Tree", text);
	theme->SetStyleBox("panel", "Tree", box(Color::Transparent, Color::Transparent, 0.f, 5.f, 0.f));
	theme->SetStyleBox("hover", "Tree", box(elevated, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("selected", "Tree", box(tint, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("focus", "Tree", box(Color::Transparent, Color::Transparent, 0.f, 0.f, 0.f));
	auto drop = box(Color::Transparent, accent, 0.f, 0.f, 0.f);
	drop->SetBorderWidth(ThemeStyleBox::Side::Top, 1.f);
	drop->SetBorderWidth(ThemeStyleBox::Side::Bottom, 1.f);
	theme->SetStyleBox("drop_mark", "Tree", drop);

	theme->SetConstant("tab_height", "TabContainer", 33);
	theme->SetConstant("tab_minimum_width", "TabContainer", 60);
	theme->SetConstant("tab_separation", "TabContainer", 0);
	theme->SetConstant("page_separation", "TabContainer", 0);
	theme->SetConstant("drop_mark_width", "TabContainer", 3);
	theme->SetColor("drop_mark_color", "TabContainer", accent);
	theme->SetStyleBox("panel", "TabContainer", box(panel, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("tab_normal", "TabContainer", box(field, Color::Transparent, 0.f, 12.5f, 5.f));
	theme->SetStyleBox("tab_hover", "TabContainer", box(elevated, Color::Transparent, 0.f, 12.5f, 5.f));
	auto selected = box(panel, accent, 0.f, 12.5f, 5.f);
	selected->SetBorderWidth(ThemeStyleBox::Side::Top, 2.f);
	theme->SetStyleBox("tab_selected", "TabContainer", selected);
	auto selectedHover = box(panel, accent, 0.f, 12.5f, 5.f);
	selectedHover->SetBorderWidth(ThemeStyleBox::Side::Top, 2.f);
	theme->SetStyleBox("tab_selected_hover", "TabContainer", selectedHover);
	theme->SetStyleBox("tab_disabled", "TabContainer", box(field, Color::Transparent, 0.f, 12.5f, 5.f));
	theme->SetStyleBox("tab_focus", "TabContainer", box(Color::Transparent, accent, 1.f, 0.f, 0.f));
	theme->SetColor("font_color", "TabContainer", muted);
	theme->SetColor("font_hover_color", "TabContainer", text);
	theme->SetColor("font_selected_color", "TabContainer", text);
	theme->SetColor("font_selected_hover_color", "TabContainer", text);
	theme->SetColor("font_disabled_color", "TabContainer", dim);

	theme->SetColor("background_color", "ScrollContainer", panel);
	theme->SetConstant("scrollbar_width", "ScrollContainer", 10);
	theme->SetConstant("grabber_minimum_size", "ScrollContainer", 25);
	theme->SetConstant("grabber_margin", "ScrollContainer", 3);
	theme->SetConstant("scroll_step", "ScrollContainer", controlHeight);
	theme->SetStyleBox("track", "ScrollContainer", box(panel, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("grabber", "ScrollContainer", box(strong, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("grabber_hover", "ScrollContainer", box(muted, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("grabber_pressed", "ScrollContainer", box(accent, Color::Transparent, 0.f, 0.f, 0.f));

	theme->SetConstant("separation", "SplitContainer", 4);
	theme->SetConstant("minimum_grab_thickness", "SplitContainer", 8);
	theme->SetConstant("grabber_length", "SplitContainer", 18);
	theme->SetConstant("grabber_width", "SplitContainer", 1);
	theme->SetConstant("grabber_separation", "SplitContainer", 5);
	theme->SetColor("grabber_color", "SplitContainer", strong);
	theme->SetColor("grabber_hover_color", "SplitContainer", accent);
	theme->SetColor("grabber_pressed_color", "SplitContainer", accent);
	theme->SetStyleBox("normal", "SplitContainer", box(background, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("hover", "SplitContainer", box(tint, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetStyleBox("pressed", "SplitContainer", box(tint, Color::Transparent, 0.f, 0.f, 0.f));

	theme->SetTypeVariation("EditorToolbarButton", "Button");
	theme->SetTypeVariation("MenuBarButton", "EditorToolbarButton");
	theme->SetConstant("minimum_height", "MenuBar", 35);
	theme->SetConstant("popup_minimum_width", "MenuBar", 250);
	theme->SetConstant("top_bar_height", "Editor", 60);
	theme->SetConstant("status_bar_height", "Editor", 28);
	theme->SetTypeVariation("EditorPrimaryButton", "Button");
	theme->SetTypeVariation("EditorWorkspaceButton", "Button");
	theme->SetTypeVariation("EditorDockTabs", "TabContainer");
	auto dockPanel = box(panel, Color::Transparent, 0.f, 3.f, 0.f);
	dockPanel->SetContentMargin(ThemeStyleBox::Side::Bottom, 3.f);
	dockPanel->SetCornerRadius(ThemeStyleBox::Corner::BottomLeft, ThemeRadii::Panel);
	dockPanel->SetCornerRadius(ThemeStyleBox::Corner::BottomRight, ThemeRadii::Panel);
	theme->SetStyleBox("panel", "EditorDockTabs", dockPanel);
	auto dockBar = box(field, Color::Transparent, 0.f, 0.f, 0.f);
	dockBar->SetCornerRadius(ThemeStyleBox::Corner::TopLeft, ThemeRadii::Panel);
	dockBar->SetCornerRadius(ThemeStyleBox::Corner::TopRight, ThemeRadii::Panel);
	theme->SetStyleBox("tabbar", "EditorDockTabs", dockBar);
	theme->SetTypeVariation("EditorDockPage", "EditorPanel");
	theme->SetStyleBox("panel", "EditorDockPage", box(panel, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorInspectorTitle", "Label");
	theme->SetTypeVariation("EditorPropertyTitle", "Label");
	theme->SetTypeVariation("EditorErrorLabel", "Label");
	theme->SetTypeVariation("EditorInspectorClassHeader", "PanelContainer");
	theme->SetTypeVariation("EditorInspectorClassLabel", "Label");
	theme->SetTypeVariation("EditorStatusLabel", "Label");
	theme->SetStyleBox("panel", "EditorInspectorClassHeader", box(elevated, Color::Transparent, 0.f, 5.f, 5.f));
	theme->SetTypeVariation("EditorResourceCollapsed", "PanelContainer");
	theme->SetStyleBox("panel", "EditorResourceCollapsed", box(Color::Transparent, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorResourceValue", "EditorPropertyValue");
	auto resourceValue = box(field, Color::Transparent, 0.f, 0.f, 0.f);
	resourceValue->SetCornerRadius(ThemeStyleBox::Corner::TopRight, ThemeRadii::Panel - 1.f);
	theme->SetStyleBox("panel", "EditorResourceValue", resourceValue);
	for (int level = 1; level <= 16; ++level)
	{
		float const accentHue = (accent.g - accent.b) / (accent.r - accent.b) / 6.f;
		float const hue = std::fmod(accentHue + (level - 1) * 0.125f, 1.f) * 6.f;
		float const chroma = accent.r - accent.b;
		float const x = chroma * (1.f - std::abs(std::fmod(hue, 2.f) - 1.f));
		Color const rotated = hue < 1.f ? Color(chroma, x, 0.f)
			: hue < 2.f ? Color(x, chroma, 0.f)
			: hue < 3.f ? Color(0.f, chroma, x)
			: hue < 4.f ? Color(0.f, x, chroma)
			: hue < 5.f ? Color(x, 0.f, chroma) : Color(chroma, 0.f, x);
		Color const color(rotated.r + accent.b, rotated.g + accent.b, rotated.b + accent.b);
		auto blend = [&color](Color const& base, float amount)
		{
			return Color(base.r + (color.r - base.r) * amount,
				base.g + (color.g - base.g) * amount, base.b + (color.b - base.b) * amount);
		};
		std::string const suffix = std::to_string(level);
		theme->SetTypeVariation("EditorResourceFrame" + suffix, "PanelContainer");
		auto frame = box(blend(panel, 0.06f), blend(border, 0.45f), 1.f, 1.f, 1.f);
		frame->SetCornerRadiusAll(ThemeRadii::Panel);
		theme->SetStyleBox("panel", "EditorResourceFrame" + suffix, frame);
		theme->SetTypeVariation("EditorResourceHeader" + suffix, "PanelContainer");
		auto header = box(blend(field, 0.28f), Color::Transparent, 0.f, 4.f, 0.f);
		header->SetContentMargin(ThemeStyleBox::Side::Right, 0.f);
		header->SetCornerRadiusAll(ThemeRadii::Panel - 1.f);
		header->SetCornerRadius(ThemeStyleBox::Corner::BottomLeft, 0.f);
		header->SetCornerRadius(ThemeStyleBox::Corner::BottomRight, 0.f);
		theme->SetStyleBox("panel", "EditorResourceHeader" + suffix, header);
		theme->SetTypeVariation("EditorSubInspector" + suffix, "PanelContainer");
		theme->SetStyleBox("panel", "EditorSubInspector" + suffix,
			box(blend(panel, 0.06f), Color::Transparent, 0.f, 4.f, 4.f));
		theme->SetTypeVariation("EditorInspectorClassHeader" + suffix, "EditorInspectorClassHeader");
		theme->SetStyleBox("panel", "EditorInspectorClassHeader" + suffix,
			box(blend(elevated, 0.12f), Color::Transparent, 0.f, 5.f, 5.f));
		theme->SetTypeVariation("EditorResourceExpanded" + suffix, "EditorScriptButton");
		for (char const* state : { "normal", "hover", "pressed", "hover_pressed" })
		{
			theme->SetStyleBox(state, "EditorResourceExpanded" + suffix,
				box(std::string(state).find("hover") != std::string::npos ? blend(field, 0.12f) : Color::Transparent,
					Color::Transparent, 0.f, 4.f, 2.5f));
		}
	}
	theme->SetFontSize("font_size", "EditorInspectorClassLabel", 15);
	theme->SetFontSize("font_size", "EditorStatusLabel", 13);
	theme->SetColor("font_color", "EditorStatusLabel", dim);
	theme->SetColor("font_color", "EditorPropertyTitle", muted);
	theme->SetFontSize("font_size", "EditorInspectorTitle", 15);
	theme->SetFontSize("font_size", "EditorPropertyTitle", 14);
	theme->SetFontSize("font_size", "EditorErrorLabel", 13);
	theme->SetColor("font_color", "EditorErrorLabel", Color(225.f / 255.f, 120.f / 255.f, 105.f / 255.f));
	theme->SetStyleBox(
		"normal",
		"EditorToolbarButton",
		box(Color::Transparent, Color::Transparent, 0.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox(
		"hover",
		"EditorToolbarButton",
		box(elevated, Color::Transparent, 0.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("pressed", "EditorToolbarButton", box(field, strong, 1.f, fieldPadding, fieldVerticalPadding));
	theme->SetStyleBox("normal", "EditorWorkspaceButton", box(tint, strong, 1.f, 12.5f, 3.75f));
	theme->SetStyleBox("hover", "EditorWorkspaceButton", box(tint, strong, 1.f, 12.5f, 3.75f));
	theme->SetColor("font_color", "EditorWorkspaceButton", accent);
	theme->SetStyleBox("normal", "EditorPrimaryButton", box(accent, accent, 1.f, 12.5f, 5.f));
	theme->SetStyleBox(
		"hover",
		"EditorPrimaryButton",
		box(Color(226.f / 255.f, 186.f / 255.f, 114.f / 255.f), Color(226.f / 255.f, 186.f / 255.f, 114.f / 255.f), 1.f, 12.5f, 5.f));
	theme->SetStyleBox("pressed", "EditorPrimaryButton", box(accent, background, 1.f, 12.5f, 5.f));
	theme->SetStyleBox("hover_pressed", "EditorPrimaryButton", box(accent, background, 1.f, 12.5f, 5.f));
	theme->SetColor("font_color", "EditorPrimaryButton", background);
	theme->SetColor("font_hover_color", "EditorPrimaryButton", background);
	theme->SetColor("font_pressed_color", "EditorPrimaryButton", background);
	theme->SetColor("font_hover_pressed_color", "EditorPrimaryButton", background);
	theme->SetColor("background", "Editor", background);
	theme->SetColor("panel", "Editor", panel);
	theme->SetColor("elevated", "Editor", elevated);
	theme->SetColor("accent", "Editor", accent);
	theme->SetColor("scene_background", "Editor", Color(32.f / 255.f, 32.f / 255.f, 32.f / 255.f));
	theme->SetConstant("icon_size", "Button", iconSize);
	theme->SetConstant("icon_separation", "Button", iconSeparation);
	theme->SetStyleBox("panel", "PanelContainer", box(panel, border, 1.f, contentPadding, contentPadding));

	theme->SetTypeVariation("EditorViewportHeader", "PanelContainer");
	theme->SetStyleBox("panel", "EditorViewportHeader", box(field, Color::Transparent, 0.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorSceneTab", "PanelContainer");
	auto sceneTab = box(panel, accent, 0.f, 7.5f, 0.f);
	sceneTab->SetBorderWidth(ThemeStyleBox::Side::Top, 2.f);
	sceneTab->SetContentMargin(ThemeStyleBox::Side::Top, 2.f);
	theme->SetStyleBox("panel", "EditorSceneTab", sceneTab);
	theme->SetTypeVariation("EditorMenuPopup", "PanelContainer");
	theme->SetStyleBox("panel", "EditorMenuPopup", box(panel, border, 1.f, 2.5f, 3.75f));
	theme->SetTypeVariation("EditorPanelAction", "EditorToolbarButton");
	theme->SetConstant("minimum_height", "EditorPanelAction", 28);
	theme->SetStyleBox("normal", "EditorPanelAction", box(Color::Transparent, Color::Transparent, 0.f, 3.75f, 2.5f));
	theme->SetStyleBox("hover", "EditorPanelAction", box(elevated, Color::Transparent, 0.f, 3.75f, 2.5f));
	theme->SetColor("font_color", "EditorPanelAction", dim);
	theme->SetTypeVariation("EditorInspectorAction", "EditorPanelAction");
	theme->SetConstant("minimum_height", "EditorInspectorAction", 24);
	theme->SetConstant("icon_size", "EditorInspectorAction", 16);
	theme->SetConstant("minimum_height", "EditorToolbarButton", 30);
	theme->SetColor("font_color", "EditorToolbarButton", muted);
	theme->SetTypeVariation("EditorMenuItem", "Button");
	theme->SetTypeVariation("EditorOutputTab", "Button");
	theme->SetStyleBox("normal", "EditorOutputTab", theme->GetStyleBox("tab_normal", "TabContainer"));
	theme->SetStyleBox("hover", "EditorOutputTab", theme->GetStyleBox("tab_hover", "TabContainer"));
	theme->SetStyleBox("pressed", "EditorOutputTab", theme->GetStyleBox("tab_selected", "TabContainer"));
	theme->SetStyleBox("hover_pressed", "EditorOutputTab", theme->GetStyleBox("tab_selected_hover", "TabContainer"));
	theme->SetColor("font_color", "EditorOutputTab", muted);
	theme->SetColor("font_pressed_color", "EditorOutputTab", text);
	theme->SetColor("font_hover_pressed_color", "EditorOutputTab", text);
	theme->SetConstant("minimum_height", "EditorOutputTab", 33);
	auto menuItem = box(Color::Transparent, Color::Transparent, 0.f, 10.f, 3.75f);
	menuItem->SetContentMargin(ThemeStyleBox::Side::Left, 32.f);
	theme->SetStyleBox("normal", "EditorMenuItem", menuItem);
	auto menuHover = box(elevated, Color::Transparent, 0.f, 10.f, 3.75f);
	menuHover->SetContentMargin(ThemeStyleBox::Side::Left, 32.f);
	theme->SetStyleBox("hover", "EditorMenuItem", menuHover);
	theme->SetStyleBox("disabled", "EditorMenuItem", menuItem);
	theme->SetColor("separator_color", "MenuBar", border);
	theme->SetTypeVariation("EditorObjectBar", "PanelContainer");
	theme->SetStyleBox("panel", "EditorObjectBar", box(field, Color::Transparent, 0.f, 7.5f, 3.75f));
	theme->SetTypeVariation("EditorGroupButton", "EditorToolbarButton");
	theme->SetColor("font_color", "EditorGroupButton", text);
	theme->SetConstant("icon_size", "EditorGroupButton", 16);
	theme->SetConstant("icon_separation", "EditorGroupButton", 4);
	for (char const* state : { "normal", "hover", "pressed", "hover_pressed", "disabled" })
	{
		theme->SetStyleBox(state, "EditorGroupButton", box(std::string(state) == "normal" ? Color::Transparent : elevated,
			Color::Transparent, 0.f, 3.f, 2.f));
	}
	theme->SetTypeVariation("EditorPropertyLabel", "Label");
	theme->SetFontSize("font_size", "EditorPropertyLabel", 14);
	theme->SetColor("font_color", "EditorPropertyLabel", muted);
	for (char const* variation : { "EditorLogTime", "EditorLogInfo", "EditorLogWarning", "EditorLogError" })
	{
		theme->SetTypeVariation(variation, "Label");
		theme->SetFontSize("font_size", variation, 14);
	}

	theme->SetColor("font_color", "EditorLogTime", dim);
	theme->SetColor("font_color", "EditorLogInfo", text);
	theme->SetColor("font_color", "EditorLogWarning", Color(226.f / 255.f, 186.f / 255.f, 114.f / 255.f));
	theme->SetColor("font_color", "EditorLogError", Color(227.f / 255.f, 152.f / 255.f, 152.f / 255.f));
	for (ClassInfo const* info : ClassDatabase::GetRegisteredClasses())
	{
		if (info != nullptr && info->m_apiType == ApiType::Runtime
			&& ClassDatabase::IsSubclassOf(info->m_className, "Node"))
		{
			theme->SetIcon(info->m_className, "EditorIcons", EditorIcons::GetIconTexture(info->m_className, "Node"));
		}
	}

	theme->SetConstant("guide_width", "Tree", 2);
	theme->SetIcon("arrow_collapsed", "Tree", EditorIcons::GetIconTexture("ChevronRight"));
	theme->SetIcon("arrow_expanded", "Tree", EditorIcons::GetIconTexture("ChevronDown"));
	theme->SetColor("guide_color", "Tree", strong);
	theme->SetColor("tn", "EditorIcons", muted);
	theme->SetColor("t2d", "EditorIcons", Color(147.f / 255.f, 208.f / 255.f, 221.f / 255.f));
	theme->SetColor("t3d", "EditorIcons", Color(166.f / 255.f, 139.f / 255.f, 212.f / 255.f));
	theme->SetColor("tui", "EditorIcons", Color(159.f / 255.f, 190.f / 255.f, 160.f / 255.f));
	theme->SetColor("terr", "EditorIcons", Color(227.f / 255.f, 152.f / 255.f, 152.f / 255.f));
	theme->SetColor("twarn", "EditorIcons", Color(226.f / 255.f, 186.f / 255.f, 114.f / 255.f));
	theme->SetColor("tsuc", "EditorIcons", Color(145.f / 255.f, 185.f / 255.f, 155.f / 255.f));
	for (auto const& icon : BuiltinIcons::Detail::kEntries)
	{
		theme->SetIcon(std::string(icon.m_name), "EditorIcons", EditorIcons::GetIconTexture(std::string(icon.m_name)));
	}

	theme->SetStyleBox("panel", "EditorPanel", box(panel, Color::Transparent, 0.f, 3.f, 3.f));

	theme->SetConstant("panel_margin", "Editor", 5);
	theme->SetConstant("content_padding", "Editor", 10);
	theme->SetConstant("spacing", "Editor", 8);
	theme->SetConstant("section_height", "Editor", 30);
	theme->SetConstant("property_label_width", "Editor", 113);
	theme->SetConstant("script_label_width", "Editor", 52);
	theme->SetConstant("unsaved_popup_width", "Editor", 540);
	theme->SetConstant("action_slot", "Editor", 23);
	theme->SetConstant("color_height", "Editor", 28);
	theme->SetConstant("minimum_width", "ColorPicker", 320);
	theme->SetConstant("shape_height", "ColorPicker", 200);
	theme->SetConstant("bar_width", "ColorPicker", 20);
	theme->SetConstant("row_height", "ColorPicker", 32);
	theme->SetConstant("spacing", "ColorPicker", 8);
	theme->SetConstant("padding", "ColorPicker", 8);
	theme->SetConstant("checker_size", "ColorPicker", 6);
	theme->SetColor("checker_light", "ColorPicker", Color(145.f / 255.f, 140.f / 255.f, 132.f / 255.f));
	theme->SetColor("checker_dark", "ColorPicker", Color(85.f / 255.f, 81.f / 255.f, 75.f / 255.f));
	theme->SetColor("cursor_color", "ColorPicker", text);
	theme->SetStyleBox("panel", "ColorPicker", box(panel, border, 1.f, 0.f, 0.f));
	theme->SetConstant("viewport_min_width", "Editor", 280);
	theme->SetConstant("viewport_min_height", "Editor", 200);
	theme->SetConstant("viewport_header_height", "Editor", 33);
	theme->SetConstant("viewport_toolbar_height", "Editor", 38);
	theme->SetConstant("scene_title_width", "Editor", 120);
	theme->SetConstant("brand_width", "Editor", 130);
	theme->SetConstant("beam_max_width", "Editor", 900);
	theme->SetConstant("beam_center_gap", "Editor", 50);
	theme->SetConstant("status_spacing", "Editor", 15);
	theme->SetConstant("popup_height", "Editor", 250);
	theme->SetConstant("popup_screen_margin", "Editor", 40);
	theme->SetConstant("separator_height", "Editor", 18);
	theme->SetConstant("children_guide_width", "Tree", 1);
	theme->SetColor("children_guide_color", "Tree", border);
	theme->SetConstant("icon_separation", "LineEdit", 8);
	theme->SetConstant("check_size", "MenuBar", 15);
	theme->SetConstant("item_padding", "MenuBar", 10);
	theme->SetConstant("shortcut_separation", "MenuBar", 25);
	theme->SetConstant("separator_width", "MenuBar", 1);
	theme->SetTypeVariation("EditorOutputFilter", "EditorPanelAction");
	theme->SetStyleBox("normal", "EditorOutputFilter", box(field, Color::Transparent, 0.f, 3.75f, 2.5f));
	theme->SetStyleBox("pressed", "EditorOutputFilter", box(elevated, Color::Transparent, 0.f, 3.75f, 2.5f));
	theme->SetStyleBox("hover_pressed", "EditorOutputFilter", box(strong, Color::Transparent, 0.f, 3.75f, 2.5f));
	theme->SetTypeVariation("EditorLogArea", "PanelContainer");
	theme->SetStyleBox("panel", "EditorLogArea", box(field, Color::Transparent, 0.f, 5.f, 5.f));
	theme->SetColor("selection_color", "EditorLogArea", Color(87.f / 255.f, 65.f / 255.f, 42.f / 255.f));
	theme->SetColor("background_color", "EditorLogScroll", field);
	theme->SetTypeVariation("EditorLogScroll", "ScrollContainer");
	theme->SetTypeVariation("EditorLogRow", "HBoxContainer");
	theme->SetConstant("separation", "EditorLogRow", compactSpacing);
	auto logFont = JetBrainsMonoFont::Create();
	for (char const* variation : { "EditorLogTime", "EditorLogInfo", "EditorLogWarning", "EditorLogError" })
	{
		theme->SetFont("font", variation, logFont);
	}

	theme->SetColor("font_color", "MenuBarButton", text);
	theme->SetColor("font_hover_color", "MenuBarButton", text);
	theme->SetConstant("project_popup_width", "Editor", 650);
	theme->SetConstant("project_popup_height", "Editor", 275);
	theme->SetConstant("project_settings_width", "Editor", 1000);
	theme->SetConstant("project_settings_height", "Editor", 650);
	theme->SetConstant("warning_popup_width", "Editor", 700);
	theme->SetConstant("warning_popup_height", "Editor", 225);
	theme->SetConstant("create_popup_height", "Editor", 300);
	theme->SetConstant("node_popup_width", "Editor", 700);
	theme->SetConstant("node_popup_height", "Editor", 600);
	theme->SetTypeVariation("SpinBoxStep", "Button");
	theme->SetFontSize("font_size", "SpinBoxStep", 12);
	theme->SetTypeVariation("SpinBoxError", "Label");
	theme->SetFontSize("font_size", "SpinBoxError", 11);
	theme->SetColor("modal_color", "PopupPanel", Color(0.f, 0.f, 0.f, 145.f / 255.f));
	theme->SetTypeVariation("EditorDialog", "PanelContainer");
	theme->SetStyleBox("panel", "EditorDialog", box(panel, strong, 1.f, 0.f, 0.f));
	theme->SetTypeVariation("EditorDialogHeader", "PanelContainer");
	theme->SetStyleBox("panel", "EditorDialogHeader", box(field, border, 1.f, 8.f, 4.f));
	theme->SetTypeVariation("EditorDialogBody", "PanelContainer");
	theme->SetStyleBox("panel", "EditorDialogBody", box(panel, Color::Transparent, 0.f, 10.f, 10.f));
	theme->SetTypeVariation("EditorDialogSidebar", "PanelContainer");
	theme->SetStyleBox("panel", "EditorDialogSidebar", box(field, Color::Transparent, 0.f, 6.f, 6.f));
	theme->SetConstant("node_sidebar_width", "Editor", 170);
	theme->SetConstant("node_description_height", "Editor", 80);
	theme->SetConstant("gizmo_size", "Editor", 104);
	ApplyThemeCornerRadii(theme);
	for (char const* state : { "tab_normal", "tab_hover", "tab_selected", "tab_selected_hover", "tab_disabled", "tab_focus" })
	{
		auto source = theme->GetStyleBox(state, "TabContainer");
		auto tab = box(source->GetBackgroundColor(), source->GetBorderColor(), 0.f, 0.f, 0.f);
		for (int i = 0; i < 4; ++i)
		{
			auto const side = static_cast<ThemeStyleBox::Side>(i);
			tab->SetContentMargin(side, source->GetContentMargin(side));
			tab->SetBorderWidth(side, source->GetBorderWidth(side));
		}
		tab->SetCornerRadius(ThemeStyleBox::Corner::TopLeft, ThemeRadii::Panel);
		tab->SetCornerRadius(ThemeStyleBox::Corner::TopRight, ThemeRadii::Panel);
		theme->SetStyleBox(state, "EditorDockTabs", tab);
	}
	theme->SetTypeVariation("EditorDockBottomTabs", "EditorDockTabs");
	for (char const* name : { "panel", "tabbar", "tab_normal", "tab_hover", "tab_selected", "tab_selected_hover", "tab_disabled", "tab_focus" })
	{
		auto source = theme->GetStyleBox(name, "EditorDockTabs");
		auto style = box(source->GetBackgroundColor(), source->GetBorderColor(), 0.f, 0.f, 0.f);
		for (int i = 0; i < 4; ++i)
		{
			auto const side = static_cast<ThemeStyleBox::Side>(i);
			style->SetContentMargin(side, source->GetContentMargin(side));
			style->SetBorderWidth(side, source->GetBorderWidth(side));
		}
		bool const panelStyle = std::string(name) == "panel";
		style->SetCornerRadius(panelStyle ? ThemeStyleBox::Corner::TopLeft : ThemeStyleBox::Corner::BottomLeft, ThemeRadii::Panel);
		style->SetCornerRadius(panelStyle ? ThemeStyleBox::Corner::TopRight : ThemeStyleBox::Corner::BottomRight, ThemeRadii::Panel);
		if (panelStyle)
		{
			style->SetContentMargin(ThemeStyleBox::Side::Top, 3.f);
			style->SetContentMargin(ThemeStyleBox::Side::Bottom, 0.f);
		}
		theme->SetStyleBox(name, "EditorDockBottomTabs", style);
	}
	for (int level = 1; level <= 16; ++level)
	{
		auto body = theme->GetStyleBox("panel", "EditorSubInspector" + std::to_string(level));
		body->SetCornerRadius(ThemeStyleBox::Corner::BottomLeft, ThemeRadii::Panel - 1.f);
		body->SetCornerRadius(ThemeStyleBox::Corner::BottomRight, ThemeRadii::Panel - 1.f);
	}
	theme->SetTypeVariation("EditorSettingsTabs", "TabContainer");
	theme->SetColor("font_color", "EditorSettingsTabs", muted);
	theme->SetColor("font_selected_color", "EditorSettingsTabs", text);
	theme->SetColor("font_selected_hover_color", "EditorSettingsTabs", text);
	for (char const* state : { "tab_normal", "tab_hover", "tab_selected", "tab_selected_hover" })
	{
		bool const active = std::string(state) == "tab_selected" || std::string(state) == "tab_selected_hover";
		auto tab = box(active || std::string(state) == "tab_hover" ? elevated : Color::Transparent,
			accent, 0.f, 12.5f, 5.f);
		tab->SetCornerRadius(ThemeStyleBox::Corner::TopLeft, ThemeRadii::Control);
		tab->SetCornerRadius(ThemeStyleBox::Corner::TopRight, ThemeRadii::Control);
		if (active)
		{
			tab->SetBorderWidth(ThemeStyleBox::Side::Top, 2.f);
		}

		theme->SetStyleBox(state, "EditorSettingsTabs", tab);
	}

	theme->SetTypeVariation("EditorSettingsTitle", "Label");
	theme->SetFontSize("font_size", "EditorSettingsTitle", 17);
	theme->SetColor("font_color", "EditorSettingsTitle", text);
	theme->SetTypeVariation("EditorSettingsPage", "MarginContainer");
	for (char const* margin : { "margin_left", "margin_top", "margin_right", "margin_bottom" })
	{
		theme->SetConstant(margin, "EditorSettingsPage", static_cast<int>(contentPadding));
	}

	theme->SetTypeVariation("EditorSettingsGroup", "BoxContainer");
	theme->SetConstant("separation", "EditorSettingsGroup", static_cast<int>(contentPadding));
	theme->SetTypeVariation("EditorSettingsRows", "BoxContainer");
	theme->SetConstant("separation", "EditorSettingsRows", compactSpacing);
	theme->SetTypeVariation("EditorSettingsSection", "BoxContainer");
	theme->SetConstant("separation", "EditorSettingsSection", static_cast<int>(contentPadding * 2.f));
	theme->SetTypeVariation("EditorSettingsEdit", "LineEdit");
	for (char const* state : { "normal", "hover", "read_only" })
	{
		auto edit = box(field, std::string(state) == "hover" ? strong : border, 1.f, fieldPadding, fieldVerticalPadding);
		edit->SetCornerRadiusAll(ThemeRadii::Control);
		theme->SetStyleBox(state, "EditorSettingsEdit", edit);
	}

	theme->SetColor("font_read_only_color", "EditorSettingsEdit", text);
	theme->SetTypeVariation("EditorSettingsTable", "PanelContainer");
	auto settingsTable = box(field, border, 1.f, contentPadding, contentPadding);
	settingsTable->SetCornerRadiusAll(ThemeRadii::Control);
	theme->SetStyleBox("panel", "EditorSettingsTable", settingsTable);
	for (int i = 0; i < 4; ++i)
	{
		theme->GetStyleBox("panel", "EditorDialog")->SetContentMargin(static_cast<ThemeStyleBox::Side>(i), 1.f);
	}
	return theme;
}

Ref<Theme> EditorThemeManager::CreateScaledTheme(Ref<Theme> const& baseTheme, float scale)
{
	if (!baseTheme.IsValid())
	{
		return {};
	}

	if (!std::isfinite(scale) || scale <= 0.f)
	{
		scale = 1.25f;
	}

	auto result    = baseTheme->Duplicate();
	auto dimension = [scale](int value, bool thin = false)
	{
		double const scaled  = static_cast<double>(value) * scale;
		double const rounded = thin ? std::floor(scaled) : std::round(scaled);
		int const    minimum = thin && value > 0 ? 1 : 0;
		return static_cast<int>(
			std::clamp(rounded, static_cast<double>(minimum), static_cast<double>(std::numeric_limits<int>::max())));
	};

	if (baseTheme->HasDefaultFontSize())
	{
		result->SetDefaultFontSize(std::max(1, dimension(baseTheme->GetDefaultFontSize())));
	}

	for (auto const& type : baseTheme->GetTypeList(Theme::DataType::FontSize))
	{
		for (auto const& name : baseTheme->GetItemList(Theme::DataType::FontSize, type))
		{
			result->SetFontSize(name, type, std::max(1, dimension(baseTheme->GetFontSize(name, type))));
		}
	}

	// Only these constants represent editor dimensions; switches and counts retain their values.
	// e.g. A user-defined mode constant is copied even when its value happens to be 20.
	static std::pair<char const*, char const*> const dimensions[] = {
		{ "OptionButton", "arrow_size" },
		{ "OptionButton", "arrow_margin" },
		{ "OptionButton", "radio_size" },
		{ "OptionButton", "radio_margin" },
		{ "OptionButton", "popup_max_height" },
		{ "OptionButtonItem", "minimum_height" },
		{ "EditorSettingsPage", "margin_left" },
		{ "EditorSettingsPage", "margin_top" },
		{ "EditorSettingsPage", "margin_right" },
		{ "EditorSettingsPage", "margin_bottom" },
		{ "EditorSettingsGroup", "separation" },
		{ "EditorSettingsRows", "separation" },
		{ "EditorSettingsSection", "separation" },
		{ "ColorPicker", "minimum_width" },
		{ "ColorPicker", "shape_height" },
		{ "ColorPicker", "bar_width" },
		{ "ColorPicker", "row_height" },
		{ "ColorPicker", "spacing" },
		{ "ColorPicker", "padding" },
		{ "ColorPicker", "checker_size" },
		{ "Editor", "node_sidebar_width" },
		{ "Editor", "node_description_height" },
		{ "Editor", "gizmo_size" },
		{ "Editor", "node_popup_height" },
		{ "Editor", "node_popup_width" },
		{ "Editor", "create_popup_height" },
		{ "Editor", "warning_popup_height" },
		{ "Editor", "warning_popup_width" },
		{ "Editor", "project_popup_height" },
		{ "Editor", "project_popup_width" },
		{ "Editor", "project_settings_height" },
		{ "Editor", "project_settings_width" },
		{ "BoxContainer", "separation" },
		{ "Button", "icon_separation" },
		{ "Button", "icon_size" },
		{ "Button", "minimum_height" },
		{ "ProgressBar", "minimum_height" },
		{ "Editor", "build_popup_width" },
		{ "EditorGroupButton", "icon_size" },
		{ "EditorGroupButton", "icon_separation" },
		{ "EditorScriptAction", "icon_size" },
		{ "EditorScriptMenu", "icon_size" },
		{ "Editor", "action_slot" },
		{ "Editor", "beam_center_gap" },
		{ "Editor", "beam_max_width" },
		{ "Editor", "brand_width" },
		{ "Editor", "color_height" },
		{ "Editor", "content_padding" },
		{ "Editor", "panel_margin" },
		{ "Editor", "popup_height" },
		{ "Editor", "popup_screen_margin" },
		{ "Editor", "property_label_width" },
		{ "Editor", "script_label_width" },
		{ "Editor", "unsaved_popup_width" },
		{ "Editor", "scene_title_width" },
		{ "Editor", "section_height" },
		{ "Editor", "separator_height" },
		{ "Editor", "spacing" },
		{ "Editor", "status_bar_height" },
		{ "Editor", "status_spacing" },
		{ "Editor", "top_bar_height" },
		{ "Editor", "viewport_header_height" },
		{ "Editor", "viewport_min_height" },
		{ "Editor", "viewport_min_width" },
		{ "Editor", "viewport_toolbar_height" },
		{ "EditorOutputTab", "minimum_height" },
		{ "EditorLogRow", "separation" },
		{ "EditorPanelAction", "minimum_height" },
		{ "EditorInspectorAction", "minimum_height" },
		{ "EditorInspectorAction", "icon_size" },
		{ "EditorToolbarButton", "minimum_height" },
		{ "Label", "line_spacing" },
		{ "LineEdit", "caret_width" },
		{ "LineEdit", "icon_separation" },
		{ "LineEdit", "minimum_height" },
		{ "MarginContainer", "margin_bottom" },
		{ "MarginContainer", "margin_left" },
		{ "MarginContainer", "margin_right" },
		{ "MarginContainer", "margin_top" },
		{ "MenuBar", "check_size" },
		{ "MenuBar", "item_padding" },
		{ "MenuBar", "minimum_height" },
		{ "MenuBar", "popup_minimum_width" },
		{ "MenuBar", "separator_width" },
		{ "MenuBar", "shortcut_separation" },
		{ "ScrollContainer", "grabber_margin" },
		{ "ScrollContainer", "grabber_minimum_size" },
		{ "ScrollContainer", "scroll_step" },
		{ "ScrollContainer", "scrollbar_width" },
		{ "SplitContainer", "grabber_length" },
		{ "SplitContainer", "grabber_separation" },
		{ "SplitContainer", "grabber_width" },
		{ "SplitContainer", "separation" },
		{ "SplitContainer", "minimum_grab_thickness" },
		{ "TabContainer", "drop_mark_width" },
		{ "TabContainer", "page_separation" },
		{ "TabContainer", "tab_height" },
		{ "TabContainer", "tab_minimum_width" },
		{ "TabContainer", "tab_separation" },
		{ "Tree", "children_guide_width" },
		{ "Tree", "fold_size" },
		{ "Tree", "guide_width" },
		{ "Tree", "icon_separation" },
		{ "Tree", "icon_size" },
		{ "Tree", "indent" },
		{ "Tree", "row_height" },
	};
	for (auto const& item : dimensions)
	{
		if (baseTheme->HasConstant(item.second, item.first))
		{
			bool const thin =
				(std::string(item.first) == "LineEdit" && std::string(item.second) == "caret_width")
				|| (std::string(item.first) == "MenuBar" && std::string(item.second) == "separator_width")
				|| (std::string(item.first) == "SplitContainer" && std::string(item.second) == "grabber_width")
				|| (std::string(item.first) == "TabContainer" && std::string(item.second) == "drop_mark_width")
				|| (std::string(item.first) == "Tree" && std::string(item.second) == "children_guide_width")
				|| (std::string(item.first) == "Tree" && std::string(item.second) == "guide_width");
			result->SetConstant(
				item.second,
				item.first,
				dimension(baseTheme->GetConstant(item.second, item.first), thin));
		}
	}

	std::set<ThemeStyleBox*> scaledBoxes;
	for (auto const& type : result->GetTypeList(Theme::DataType::StyleBox))
	{
		for (auto const& name : result->GetItemList(Theme::DataType::StyleBox, type))
		{
			auto box = result->GetStyleBox(name, type);
			if (!scaledBoxes.insert(box.Get()).second)
			{
				continue;
			}

			for (int i = 0; i < 4; ++i)
			{
				auto const  side   = static_cast<ThemeStyleBox::Side>(i);
				float const border = box->GetBorderWidth(side);
				auto const corner = static_cast<ThemeStyleBox::Corner>(i);
				box->SetCornerRadius(corner, box->GetCornerRadius(corner) * scale);
				box->SetContentMargin(side, box->GetContentMargin(side) * scale);
				box->SetBorderWidth(side, border > 0.f ? std::max(1.f, std::floor(border * scale)) : 0.f);
			}
		}
	}

	return result;
}

std::filesystem::path EditorThemeManager::GetSettingsDirectory()
{
	wchar_t* local  = nullptr;
	size_t   length = 0;
	_wdupenv_s(&local, &length, L"LOCALAPPDATA");
	auto directory =
		(local != nullptr ? std::filesystem::path(local) : std::filesystem::temp_directory_path()) / L"MingEngine";
	free(local);
	return directory;
}

float EditorThemeManager::LoadScale()
{
	std::ifstream input(GetSettingsDirectory() / L"EditorSettings.json");
	if (!input)
	{
		return 1.25f;
	}
	auto settings = nlohmann::json::parse(input, nullptr, false);
	if (settings.is_object() && settings.contains("scale") && settings["scale"].is_number())
	{
		float const scale = settings["scale"].get<float>();
		if (scale == 1.f || scale == 1.25f || scale == 1.5f || scale == 2.f)
		{
			return scale;
		}
	}
	return 1.25f;
}

bool EditorThemeManager::SaveScale(float scale)
{
	if (scale != 1.f && scale != 1.25f && scale != 1.5f && scale != 2.f)
	{
		return false;
	}
	std::error_code error;
	std::filesystem::create_directories(GetSettingsDirectory(), error);
	if (error)
	{
		return false;
	}
	std::ofstream output(GetSettingsDirectory() / L"EditorSettings.json");
	output << nlohmann::json({ { "scale", scale } }).dump(2);
	output.flush();
	return output.good();
}
