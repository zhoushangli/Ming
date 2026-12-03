#include "MingEngine/Scene/GUI/LineEdit.hpp"
#include "MingEngine/Core/Render/VertexUtils.hpp"

#include "MingEngine/Scene/GUI/ThemeDatabase.hpp"

#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Editor/EditorNode.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Scene/GUI/MenuBar.hpp"
#include "MingEngine/Scene/GUI/PopupPanel.hpp"
#include "MingEngine/Scene/GUI/PanelContainer.hpp"
#include "MingEngine/Scene/GUI/VBoxContainer.hpp"

#include <algorithm>
#include <cmath>
#include <string>

LineEdit::LineEdit()
{
	SetFocusMode(FocusMode::All);
	SetMouseFilter(MouseFilter::Stop);
}

LineEdit::~LineEdit()
{
	if (auto* popup = ObjectDatabase::GetInstance<PopupPanel>(m_contextMenuID))
	{
		popup->SetClosedCallback({});
		popup->SetKeyCallback({});
		popup->SetPointerCallback({});
		popup->Close(false);
		popup->QueueFree();
	}

	if (EditorNode* editor = EditorNode::Get())
	{
		editor->GetUndoRedo().ClearHistory(GetObjectID());
	}
}

void LineEdit::BindMethods()
{
	BIND_THEME_ITEM(Theme::DataType::Font, LineEdit, font);
	BIND_THEME_ITEM(Theme::DataType::FontSize, LineEdit, font_size);
	BIND_THEME_ITEM(Theme::DataType::Constant, LineEdit, minimum_height);
	BIND_THEME_ITEM(Theme::DataType::Constant, LineEdit, caret_width);
	BIND_THEME_ITEM(Theme::DataType::Constant, LineEdit, icon_separation);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, font_color);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, font_read_only_color);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, font_disabled_color);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, font_placeholder_color);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, selection_color);
	BIND_THEME_ITEM(Theme::DataType::Color, LineEdit, caret_color);
	BIND_THEME_ITEM(Theme::DataType::StyleBox, LineEdit, normal);
	BIND_THEME_ITEM(Theme::DataType::StyleBox, LineEdit, hover);
	BIND_THEME_ITEM(Theme::DataType::StyleBox, LineEdit, read_only);
	BIND_THEME_ITEM(Theme::DataType::StyleBox, LineEdit, disabled);
	BIND_THEME_ITEM(Theme::DataType::StyleBox, LineEdit, focus);

	ClassDatabase::BindMethod(
		"RestoreEditState",
		&LineEdit::RestoreEditState,
		{ "text", "cursorColumn", "scrollOffset" });
}

bool LineEdit::IsTextCodepoint(char32_t codepoint)
{
	return codepoint >= 0x20 && !(codepoint >= 0x7f && codepoint <= 0x9f)
		   && !(codepoint >= 0xd800 && codepoint <= 0xdfff) && codepoint <= 0x10ffff && codepoint != 0x2028
		   && codepoint != 0x2029;
}

String LineEdit::FilterText(String const& text)
{
	std::u32string filtered;
	filtered.reserve(text.Length());
	for (uint32_t i = 0; i < text.Length(); ++i)
	{
		if (IsTextCodepoint(text[i]))
		{
			filtered.push_back(text[i]);
		}
	}

	return String(filtered.data(), static_cast<uint32_t>(filtered.size()));
}

void LineEdit::SetText(String const& text)
{
	String const   filtered = FilterText(text);
	ObjectID const id       = GetObjectID();
	EndEditing();
	LineEdit* edit = ObjectDatabase::GetInstance<LineEdit>(id);
	if (edit == nullptr || edit->m_editing)
	{
		return;
	}

	if (EditorNode* editor = EditorNode::Get())
	{
		editor->GetUndoRedo().ClearHistory(GetObjectID());
	}

	m_text            = filtered;
	m_cursorColumn    = 0;
	m_selectionAnchor = 0;
	m_scrollOffset    = 0.f;
	m_selecting       = false;
	UpdateTextLayout();
}

void LineEdit::SetPlaceholder(String const& text)
{
	m_placeholder = FilterText(text);
	UpdateTextLayout();
}

void LineEdit::SetFont(Ref<FontResource> const& font)
{
	AddThemeFontOverride("font", font);
}

void LineEdit::SetFontSize(int fontSize)
{
	AddThemeFontSizeOverride("font_size", fontSize);
}

void LineEdit::SetPadding(Vector2 const& padding)
{
	if (!std::isfinite(padding.x) || !std::isfinite(padding.y))
	{
		return;
	}

	m_padding            = Vector2(std::max(0.f, padding.x), std::max(0.f, padding.y));
	m_hasPaddingOverride = true;
	OnThemeChanged();
	PropagateMinimumSizeChanged();
}

void LineEdit::RemovePaddingOverride()
{
	if (m_hasPaddingOverride)
	{
		m_hasPaddingOverride = false;
		OnThemeChanged();
		PropagateMinimumSizeChanged();
	}
}

float LineEdit::GetContentMargin(ThemeStyleBox::Side side) const
{
	if (m_hasPaddingOverride)
	{
		return side == ThemeStyleBox::Side::Left || side == ThemeStyleBox::Side::Right ? m_padding.x : m_padding.y;
	}

	float margin = 0.f;
	for (auto const& style : { m_themeCache.normal, m_themeCache.hover, m_themeCache.read_only, m_themeCache.disabled })
	{
		if (style.IsValid())
		{
			margin = std::max(margin, style->GetContentMargin(side));
		}
	}

	return margin;
}

Vector2 LineEdit::GetPadding() const
{
	return Vector2(
		std::max(GetContentMargin(ThemeStyleBox::Side::Left), GetContentMargin(ThemeStyleBox::Side::Right)),
		std::max(GetContentMargin(ThemeStyleBox::Side::Top), GetContentMargin(ThemeStyleBox::Side::Bottom)));
}

void LineEdit::OnThemeChanged()
{
	UpdateTextLayout();
}

void LineEdit::SetEditable(bool editable)
{
	if (m_editable == editable)
	{
		return;
	}
	CloseContextMenu(false);

	m_editable = editable;
	QueueRedraw();
	if (!editable)
	{
		EndEditing();
	}
}

void LineEdit::SetDisabled(bool disabled)
{
	if (m_disabled == disabled)
	{
		return;
	}
	CloseContextMenu(false);

	m_disabled = disabled;
	QueueRedraw();
	if (disabled)
	{
		m_selecting = false;
		Deselect();
		ObjectID const id = GetObjectID();
		EndEditing();
		if (LineEdit* edit = ObjectDatabase::GetInstance<LineEdit>(id);
			edit != nullptr && edit->m_disabled && edit->GetViewport() != nullptr)
		{
			edit->GetViewport()->CancelGuiInteraction(edit);
		}
	}
}

bool LineEdit::BeginEditing()
{
	if (!m_editable || m_disabled || m_isPreDeleting || IsQueuedForDeletion() || !IsVisibleInHierarchy()
		|| (GetViewport() != nullptr && !GetViewport()->IsWindowFocused()))
	{
		return false;
	}

	if (m_editing)
	{
		return true;
	}

	m_editing               = true;
	uint64_t const version  = ++m_editVersion;
	ObjectID const id       = GetObjectID();
	auto           callback = m_editingStartedCallback;
	String const   value    = m_text;
	if (callback)
	{
		callback(value);
	}

	LineEdit* edit = ObjectDatabase::GetInstance<LineEdit>(id);
	return edit != nullptr && edit->m_editing && edit->m_editVersion == version && edit->m_editable && !edit->m_disabled
		   && !edit->m_isPreDeleting && !edit->IsQueuedForDeletion() && edit->IsVisibleInHierarchy();
}

void LineEdit::EndEditing(EditEndReason reason)
{
	if (!m_editing)
	{
		return;
	}

	m_editing = false;
	++m_editVersion;
	m_selecting = false;
	QueueRedraw();

	auto         callback = m_editingEndedCallback;
	String const value    = m_text;
	if (callback)
	{
		callback(value, reason);
	}
}

Vector2 LineEdit::GetInternalMinimumSize() const
{
	float width  = 0.f;
	float height = static_cast<float>(m_themeCache.font_size);
	if (m_themeCache.font.IsValid() && m_themeCache.font->GetFontRID().IsValid() && g_engine != nullptr
		&& g_engine->m_textServer != nullptr)
	{
		TextLine const minimum = g_engine->m_textServer->GetTextLine(
			m_themeCache.font->GetFontRID(),
			std::string(m_minimumCharacterWidth, 'W'),
			static_cast<float>(m_themeCache.font_size));
		width  = minimum.m_width;
		height = std::abs(minimum.m_config.m_ascent) + std::abs(minimum.m_config.m_descent);
	}

	Vector2 const margins(
		GetContentMargin(ThemeStyleBox::Side::Left) + GetContentMargin(ThemeStyleBox::Side::Right),
		GetContentMargin(ThemeStyleBox::Side::Top) + GetContentMargin(ThemeStyleBox::Side::Bottom));
	return Vector2(
		std::max(1.f, width) + margins.x
			+ (m_icon.IsValid() ? m_themeCache.font_size + static_cast<float>(m_themeCache.icon_separation) : 0.f),
		std::max(height + margins.y, static_cast<float>(std::max(0, m_themeCache.minimum_height))));
}

void LineEdit::SetIcon(Ref<TextureResource> const& icon)
{
	m_icon = icon;
	PropagateMinimumSizeChanged();
	EnsureCursorVisible();
	QueueRedraw();
}

void LineEdit::SetMinimumCharacterWidth(int width)
{
	m_minimumCharacterWidth = std::max(1, width);
	PropagateMinimumSizeChanged();
}

void LineEdit::UpdateTextLayout()
{
	m_line            = {};
	m_placeholderLine = {};
	if (m_themeCache.font.IsValid() && m_themeCache.font->GetFontRID().IsValid() && g_engine != nullptr
		&& g_engine->m_textServer != nullptr)
	{
		TextServer* server = g_engine->m_textServer;
		m_line =
			server->GetTextLine(m_themeCache.font->GetFontRID(), m_text, static_cast<float>(m_themeCache.font_size));
		m_placeholderLine = server->GetTextLine(
			m_themeCache.font->GetFontRID(),
			m_placeholder,
			static_cast<float>(m_themeCache.font_size));
	}

	EnsureCursorVisible();
	ResetCaretBlink();
}

AABB2 LineEdit::GetContentRect() const
{
	Vector2 const size = GetSize();
	Vector2 const start(
		std::min(
			size.x,
			GetContentMargin(ThemeStyleBox::Side::Left)
				+ (m_icon.IsValid() ? m_themeCache.font_size + static_cast<float>(m_themeCache.icon_separation) : 0.f)),
		std::min(size.y, GetContentMargin(ThemeStyleBox::Side::Top)));
	return AABB2(
		start,
		Vector2(
			std::max(start.x, size.x - GetContentMargin(ThemeStyleBox::Side::Right)),
			std::max(start.y, size.y - GetContentMargin(ThemeStyleBox::Side::Bottom))));
}

float LineEdit::GetColumnPosition(int column) const
{
	if (column >= 0 && column < static_cast<int>(m_line.m_glyphs.size()))
	{
		return m_line.m_glyphs[column].m_posX;
	}

	return m_line.m_width;
}

void LineEdit::EnsureCursorVisible()
{
	float const width =
		std::max(0.f, GetContentRect().GetWidth() - static_cast<float>(std::max(1, m_themeCache.caret_width)));
	float const position = GetColumnPosition(m_cursorColumn);
	if (position < m_scrollOffset)
	{
		m_scrollOffset = position;
	}
	else if (position > m_scrollOffset + width)
	{
		m_scrollOffset = position - width;
	}

	m_scrollOffset = std::clamp(m_scrollOffset, 0.f, std::max(0.f, m_line.m_width - width));
}

void LineEdit::MoveCursor(int column, bool select)
{
	m_cursorColumn = std::clamp(column, 0, static_cast<int>(m_text.Length()));
	if (!select)
	{
		m_selectionAnchor = m_cursorColumn;
	}

	EnsureCursorVisible();
	ResetCaretBlink();
}

CursorShape LineEdit::GetCursorShape([[maybe_unused]] Vector2 const& localPosition) const
{
	return m_editable && !m_disabled ? CursorShape::IBeam : CursorShape::Arrow;
}

void LineEdit::SetCursorColumn(int column)
{
	MoveCursor(column, false);
}

int LineEdit::GetSelectionFromColumn() const
{
	return std::min(m_selectionAnchor, m_cursorColumn);
}

int LineEdit::GetSelectionToColumn() const
{
	return std::max(m_selectionAnchor, m_cursorColumn);
}

String LineEdit::GetSelectedText() const
{
	return m_text.Substr(GetSelectionFromColumn(), GetSelectionToColumn() - GetSelectionFromColumn());
}

void LineEdit::Select(int from, int to)
{
	m_selectionAnchor = std::clamp(from, 0, static_cast<int>(m_text.Length()));
	MoveCursor(to, true);
}

void LineEdit::SelectAll()
{
	Select(0, static_cast<int>(m_text.Length()));
}

void LineEdit::Deselect()
{
	m_selectionAnchor = m_cursorColumn;
	QueueRedraw();
}

void LineEdit::ReplaceSelection(String const& text)
{
	String const previousText   = m_text;
	int const    previousCursor = m_cursorColumn;
	float const  previousScroll = m_scrollOffset;

	int const    from    = GetSelectionFromColumn();
	int const    to      = GetSelectionToColumn();
	String const result  = m_text.Substr(0, from) + text + m_text.Substr(to);
	bool const   changed = result != m_text;
	if (changed && !BeginEditing())
	{
		return;
	}

	m_text            = result;
	m_cursorColumn    = from + static_cast<int>(text.Length());
	m_selectionAnchor = m_cursorColumn;
	UpdateTextLayout();

	if (changed)
	{
		if (EditorNode* editor = EditorNode::Get())
		{
			EditorUndoRedo& history = editor->GetUndoRedo();
			if (history.CreateAction("Edit Text", GetObjectID()))
			{
				history.AddDoMethod(this, "RestoreEditState", { m_text, m_cursorColumn, m_scrollOffset });
				history.AddUndoMethod(this, "RestoreEditState", { previousText, previousCursor, previousScroll });
				history.CommitAction(false);
			}
		}

		EmitTextChanged();
	}
}

void LineEdit::RestoreEditState(String const& text, int cursorColumn, float scrollOffset)
{
	bool const changed = m_text != text;
	if (changed && !BeginEditing())
	{
		return;
	}

	m_text            = text;
	m_cursorColumn    = std::clamp(cursorColumn, 0, static_cast<int>(m_text.Length()));
	m_selectionAnchor = m_cursorColumn;
	m_scrollOffset    = scrollOffset;
	m_selecting       = false;
	UpdateTextLayout();

	if (changed)
	{
		EmitTextChanged();
	}
}

void LineEdit::EmitTextChanged()
{
	auto         callback = m_textChangedCallback;
	String const value    = m_text;
	if (callback)
	{
		callback(value);
	}
}

void LineEdit::CopyText()
{
	if (!m_disabled && HasSelection() && g_engine != nullptr && g_engine->m_windowSystem != nullptr)
	{
		g_engine->m_windowSystem->SetClipboardText(GetSelectedText());
	}
}

void LineEdit::CutText()
{
	if (!m_disabled && m_editable && HasSelection() && g_engine != nullptr && g_engine->m_windowSystem != nullptr
		&& g_engine->m_windowSystem->SetClipboardText(GetSelectedText()))
	{
		ReplaceSelection(String());
	}
}

void LineEdit::PasteText()
{
	if (m_disabled || !m_editable || g_engine == nullptr || g_engine->m_windowSystem == nullptr)
	{
		return;
	}

	String const text = FilterText(g_engine->m_windowSystem->GetClipboardText());
	if (!text.IsEmpty())
	{
		ReplaceSelection(text);
	}
}

void LineEdit::Undo()
{
	if (EditorNode* editor = EditorNode::Get(); editor != nullptr && m_editable && !m_disabled)
	{
		editor->GetUndoRedo().Undo(GetObjectID());
	}
}

void LineEdit::Redo()
{
	if (EditorNode* editor = EditorNode::Get(); editor != nullptr && m_editable && !m_disabled)
	{
		editor->GetUndoRedo().Redo(GetObjectID());
	}
}

bool LineEdit::HasUndo() const
{
	EditorNode* editor = EditorNode::Get();
	return editor != nullptr && editor->GetUndoRedo().HasUndo(GetObjectID());
}

bool LineEdit::HasRedo() const
{
	EditorNode* editor = EditorNode::Get();
	return editor != nullptr && editor->GetUndoRedo().HasRedo(GetObjectID());
}

int LineEdit::GetColumnAtPosition(float localX) const
{
	float const position = localX - GetContentRect().m_mins.x + m_scrollOffset;
	int         column   = 0;
	float       distance = std::abs(position - GetColumnPosition(0));
	for (int i = 1; i <= static_cast<int>(m_line.m_glyphs.size()); ++i)
	{
		float const nextDistance = std::abs(position - GetColumnPosition(i));
		if (nextDistance < distance)
		{
			distance = nextDistance;
			column   = i;
		}
	}

	return column;
}

int LineEdit::GetWordColumn(int column, bool right) const
{
	std::vector<int> const breaks = TextServer::GetWordBreaks(m_text);
	if (right)
	{
		for (size_t index = 1; index < breaks.size(); index += 2)
		{
			if (breaks[index] > column)
			{
				return breaks[index];
			}
		}
		return static_cast<int>(m_text.Length());
	}
	for (int index = static_cast<int>(breaks.size()) - 2; index >= 0; index -= 2)
	{
		if (breaks[index] < column)
		{
			return breaks[index];
		}
	}
	return 0;
}

void LineEdit::SelectWord(int column)
{
	if (m_text.IsEmpty())
	{
		return;
	}
	column = std::min(column, static_cast<int>(m_text.Length()) - 1);
	std::vector<int> const words = TextServer::GetWordBreaks(m_text);
	int previousEnd = 0;
	for (size_t index = 0; index + 1 < words.size(); index += 2)
	{
		if (column < words[index])
		{
			Select(previousEnd, words[index]);
			return;
		}
		if (column < words[index + 1])
		{
			Select(words[index], words[index + 1]);
			return;
		}
		previousEnd = words[index + 1];
	}
	Select(previousEnd, static_cast<int>(m_text.Length()));
}

void LineEdit::CloseContextMenu(bool restoreFocus)
{
	if (auto* popup = ObjectDatabase::GetInstance<PopupPanel>(m_contextMenuID))
	{
		popup->Close(restoreFocus);
	}
	m_contextMenuOpen = false;
}

void LineEdit::OpenContextMenu(Vector2 const& position)
{
	if (GetViewport() == nullptr)
	{
		return;
	}
	PopupPanel* popup = ObjectDatabase::GetInstance<PopupPanel>(m_contextMenuID);
	if (popup == nullptr)
	{
		popup = MemNew<PopupPanel>();
		popup->SetSerializable(false);
		popup->SetName("LineEditContextMenu");
		m_contextMenuID = popup->GetObjectID();
		GetViewport()->AddNode(popup);
		m_contextPanel = MemNew<PanelContainer>();
		m_contextPanel->SetThemeTypeVariation("EditorMenuPopup");
		popup->AddNode(m_contextPanel);
		m_contextContent = MemNew<VBoxContainer>();
		m_contextContent->SetSeparation(0.f);
		m_contextPanel->AddNode(m_contextContent);
		popup->SetKeyCallback([this](InputEvent const& event) { HandleContextMenuKey(event); });
		popup->SetClosedCallback([this]()
		{
			m_contextMenuOpen = false;
			if (!HasFocus())
			{
				EndEditing(EditEndReason::FocusLost);
			}
		});
	}
	for (Node* child : m_contextContent->GetChildren())
	{
		static_cast<Control*>(child)->SetVisible(false);
		child->QueueFree();
	}
		bool const clipboard = g_engine != nullptr && g_engine->m_windowSystem != nullptr;
	std::vector<MenuBar::MenuItem> items = {
		{ "Undo", [this]() { Undo(); }, "Ctrl+Z" },
		{ "Redo", [this]() { Redo(); }, "Ctrl+Shift+Z" },
		{ "Cut", [this]() { CutText(); }, "Ctrl+X" },
		{ "Copy", [this]() { CopyText(); }, "Ctrl+C" },
		{ "Paste", [this]() { PasteText(); }, "Ctrl+V" },
		{ "Select All", [this]() { SelectAll(); }, "Ctrl+A" }
	};
	items[0].m_enabled = m_editable && HasUndo();
	items[1].m_enabled = m_editable && HasRedo();
	items[2].m_enabled = m_editable && HasSelection() && clipboard;
	items[3].m_enabled = HasSelection() && clipboard;
	items[4].m_enabled = m_editable && clipboard
		&& !FilterText(g_engine->m_windowSystem->GetClipboardText()).IsEmpty();
	items[5].m_enabled = !m_text.IsEmpty();
	m_contextButtons = MenuBar::CreatePopupItems(m_contextContent, this, items, [this]() { CloseContextMenu(); });
	for (Button* button : m_contextButtons)
	{
		button->SetFocusMode(FocusMode::All);
	}
	m_contextActive = -1;
	m_contextMenuOpen = true;
	ObjectID const id = GetObjectID();
	popup->Open(this);
	if (ObjectDatabase::GetInstance<LineEdit>(id) != this || !popup->IsVisible())
	{
		return;
	}
	GetSceneTree()->FlushContainerUpdate();
	Vector2 const bounds(GetViewport()->GetOutputResolution());
	Vector2 size = m_contextPanel->GetCombinedMinimumSize();
	size.x = std::max(size.x, static_cast<float>(GetThemeConstant("popup_minimum_width", "MenuBar")));
	m_contextPanel->UpdateSize(size);
	m_contextPanel->SetPosition(Vector2(
		std::clamp(position.x, 0.f, std::max(0.f, bounds.x - size.x)),
		std::clamp(position.y, 0.f, std::max(0.f, bounds.y - size.y))));
	GetSceneTree()->FlushContainerUpdate();
	MenuBar::LayoutPopupItems(m_contextButtons);
}

void LineEdit::HandleContextMenuKey(InputEvent const& event)
{
	if (event.m_type != InputEventType::Key || !event.m_pressed)
	{
		return;
	}
	Control* focus = GetViewport()->GetGuiFocus();
	for (int index = 0; index < static_cast<int>(m_contextButtons.size()); ++index)
	{
		if (m_contextButtons[index] == focus)
		{
			m_contextActive = index;
			break;
		}
	}
	if (event.m_keyCode == GLFW_KEY_ESCAPE)
	{
		CloseContextMenu();
	}
	else if (event.m_keyCode == GLFW_KEY_UP || event.m_keyCode == GLFW_KEY_DOWN)
	{
		int const count = static_cast<int>(m_contextButtons.size());
		for (int step = 0; step < count; ++step)
		{
			m_contextActive = (m_contextActive + (event.m_keyCode == GLFW_KEY_DOWN ? 1 : count - 1)) % count;
			if (!m_contextButtons[m_contextActive]->IsDisabled())
			{
				break;
			}
		}
		for (int index = 0; index < count; ++index)
		{
			if (index == m_contextActive && !m_contextButtons[index]->IsDisabled())
			{
				m_contextButtons[index]->GrabFocus();
			}
		}
	}
	else if ((event.m_keyCode == GLFW_KEY_ENTER || event.m_keyCode == GLFW_KEY_KP_ENTER) && m_contextActive >= 0)
	{
		Button* button = m_contextButtons[m_contextActive];
		if (!button->IsDisabled())
		{
			button->GuiInput(event);
			InputEvent release = event;
			release.m_pressed = false;
			button->GuiInput(release);
		}
	}
}

bool LineEdit::GuiInput(InputEvent const& event)
{
	if (m_disabled)
	{
		return false;
	}

	switch (event.m_type)
	{
	case InputEventType::MouseButton:
		if (event.m_mouseButton == GLFW_MOUSE_BUTTON_RIGHT && event.m_pressed)
		{
			if (!HasSelection())
			{
				MoveCursor(GetColumnAtPosition(event.m_position.x), false);
			}
			OpenContextMenu(GetGlobalPosition() + event.m_position);
			return true;
		}
		if (event.m_mouseButton != GLFW_MOUSE_BUTTON_LEFT)
		{
			break;
		}

		if (event.m_pressed)
		{
			double const now = glfwGetTime();
			Vector2 const distance = event.m_position - m_lastClickPosition;
			m_clickCount = now - m_lastClickTime < 0.35 && distance.GetLengthSquared() < 25.f
				? m_clickCount % 3 + 1 : 1;
			m_lastClickTime = now;
			m_lastClickPosition = event.m_position;
			int const column = GetColumnAtPosition(event.m_position.x);
			if ((event.m_modifiers & GLFW_MOD_SHIFT) != 0)
			{
				MoveCursor(column, true);
			}
			else if (m_clickCount == 2)
			{
				SelectWord(column);
			}
			else if (m_clickCount == 3)
			{
				SelectAll();
			}
			else
			{
				MoveCursor(column, false);
			}
			m_selecting = true;
		}
		else
		{
			m_selecting = false;
		}

		return true;
	case InputEventType::MouseMotion:
		if (m_selecting)
		{
			MoveCursor(GetColumnAtPosition(event.m_position.x), true);
			return true;
		}
		break;
	case InputEventType::Text:
		if (!HasFocus())
		{
			break;
		}

		if (m_editable && IsTextCodepoint(event.m_codepoint))
		{
			char32_t const codepoint = static_cast<char32_t>(event.m_codepoint);
			ReplaceSelection(String(&codepoint, 1));
		}

		return true;
	case InputEventType::Key:
	{
		if (!HasFocus() || !event.m_pressed)
		{
			return false;
		}

		bool const shift   = (event.m_modifiers & GLFW_MOD_SHIFT) != 0;
		bool const command = (event.m_modifiers & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER)) != 0;
		if (!command
			&& (event.m_keyCode == GLFW_KEY_ENTER || event.m_keyCode == GLFW_KEY_KP_ENTER
				|| event.m_keyCode == GLFW_KEY_ESCAPE))
		{
			if (!event.m_repeat)
			{
				EndEditing(event.m_keyCode == GLFW_KEY_ESCAPE ? EditEndReason::Cancelled : EditEndReason::Submitted);
			}

			return true;
		}

		if (event.m_keyCode == GLFW_KEY_A && (event.m_modifiers & GLFW_MOD_CONTROL) != 0
			&& (event.m_modifiers & (GLFW_MOD_ALT | GLFW_MOD_SUPER)) == 0)
		{
			SelectAll();
			return true;
		}

		if (command)
		{
			if ((event.m_modifiers & GLFW_MOD_CONTROL) != 0
				&& (event.m_modifiers & (GLFW_MOD_ALT | GLFW_MOD_SUPER)) == 0)
			{
				if (event.m_keyCode == GLFW_KEY_LEFT || event.m_keyCode == GLFW_KEY_RIGHT)
				{
					bool const right = event.m_keyCode == GLFW_KEY_RIGHT;
					MoveCursor(HasSelection() && !shift ? (right ? GetSelectionToColumn() : GetSelectionFromColumn())
						: GetWordColumn(m_cursorColumn, right), shift);
					return true;
				}
				if (event.m_keyCode == GLFW_KEY_BACKSPACE || event.m_keyCode == GLFW_KEY_DELETE)
				{
					if (m_editable)
					{
						if (!HasSelection())
						{
							m_selectionAnchor = GetWordColumn(m_cursorColumn, event.m_keyCode == GLFW_KEY_DELETE);
						}
						ReplaceSelection(String());
					}
					return true;
				}
				if (event.m_keyCode == GLFW_KEY_Z)
				{
					if (shift)
					{
						Redo();
					}
					else
					{
						Undo();
					}

					return true;
				}

				if (!shift)
				{
					switch (event.m_keyCode)
					{
					case GLFW_KEY_C:
					case GLFW_KEY_INSERT:
						CopyText();
						return true;
					case GLFW_KEY_X:
						CutText();
						return true;
					case GLFW_KEY_V:
						PasteText();
						return true;
					case GLFW_KEY_Y:
						Redo();
						return true;
					}
				}
			}

			return false;
		}

		if (shift && event.m_keyCode == GLFW_KEY_INSERT)
		{
			PasteText();
			return true;
		}

		if (shift && event.m_keyCode == GLFW_KEY_DELETE)
		{
			CutText();
			return true;
		}

		switch (event.m_keyCode)
		{
		case GLFW_KEY_LEFT:
			MoveCursor(HasSelection() && !shift ? GetSelectionFromColumn() : m_cursorColumn - 1, shift);
			return true;
		case GLFW_KEY_RIGHT:
			MoveCursor(HasSelection() && !shift ? GetSelectionToColumn() : m_cursorColumn + 1, shift);
			return true;
		case GLFW_KEY_HOME:
			MoveCursor(0, shift);
			return true;
		case GLFW_KEY_END:
			MoveCursor(static_cast<int>(m_text.Length()), shift);
			return true;
		case GLFW_KEY_BACKSPACE:
		case GLFW_KEY_DELETE:
			if (m_editable)
			{
				if (!HasSelection())
				{
					int const adjacent =
						event.m_keyCode == GLFW_KEY_BACKSPACE ? m_cursorColumn - 1 : m_cursorColumn + 1;
					m_selectionAnchor = std::clamp(adjacent, 0, static_cast<int>(m_text.Length()));
				}

				ReplaceSelection(String());
			}

			return true;
		default:
			return false;
		}
	}
	}

	return false;
}

void LineEdit::ResetCaretBlink()
{
	m_caretVisible   = true;
	m_caretBlinkTime = 0.f;
	QueueRedraw();
}

void LineEdit::DrawContent()
{
	AABB2 const content = GetContentRect();
	if (content.GetWidth() <= 0.f || content.GetHeight() <= 0.f)
	{
		return;
	}

	auto drawClippedRect = [this, &content](AABB2 const& rect, Color const& color)
	{
		AABB2 const clipped(
			std::max(rect.m_mins.x, content.m_mins.x),
			std::max(rect.m_mins.y, content.m_mins.y),
			std::min(rect.m_maxs.x, content.m_maxs.x),
			std::min(rect.m_maxs.y, content.m_maxs.y));
		if (clipped.GetWidth() > 0.f && clipped.GetHeight() > 0.f)
		{
			DrawRect(clipped, color);
		}
	};

	float const height  = std::abs(m_line.m_config.m_ascent) + std::abs(m_line.m_config.m_descent);
	float const top     = content.m_mins.y + (content.GetHeight() - height) * 0.5f;
	float const originX = content.m_mins.x - m_scrollOffset;
	if (HasSelection())
	{
		drawClippedRect(
			AABB2(
				originX + GetColumnPosition(GetSelectionFromColumn()),
				top,
				originX + GetColumnPosition(GetSelectionToColumn()),
				top + height),
			m_themeCache.selection_color);
	}

	bool const      placeholder = m_text.IsEmpty();
	TextLine const& line        = placeholder ? m_placeholderLine : m_line;
	Color const     textColor =
		m_disabled ? m_themeCache.font_disabled_color
				   : (placeholder ? m_themeCache.font_placeholder_color
								  : (!m_editable ? m_themeCache.font_read_only_color : m_themeCache.font_color));
	if (m_themeCache.font.IsValid() && m_themeCache.font->GetFontRID().IsValid() && g_engine != nullptr
		&& g_engine->m_textServer != nullptr)
	{
		std::vector<Vertex> vertices;
		std::vector<unsigned int> indices;
		Ref<TextureResource> atlas;
		auto flushText = [&]()
		{
			DrawTriangles(vertices, indices, atlas);
			vertices.clear();
			indices.clear();
		};

		float const lineHeight = std::abs(line.m_config.m_ascent) + std::abs(line.m_config.m_descent);
		float const baseline   = content.m_mins.y + (content.GetHeight() - lineHeight) * 0.5f + line.m_config.m_ascent;
		for (TextLineGlyph const& glyph : line.m_glyphs)
		{
			GlyphTexture const* texture = g_engine->m_textServer->GetOrCreateGlyphTexture(
				m_themeCache.font->GetFontRID(),
				glyph.m_glyphIndex,
				m_themeCache.font_size);
			if (texture == nullptr || !texture->m_texture.IsValid())
			{
				continue;
			}

			GlyphImage const& bitmap = texture->m_bitmap;
			Vector2 const     position(
				content.m_mins.x + glyph.m_posX + static_cast<float>(bitmap.m_offsetX)
					- (placeholder ? 0.f : m_scrollOffset),
				baseline + static_cast<float>(bitmap.m_offsetY));
			Vector2 const size(static_cast<float>(bitmap.m_width), static_cast<float>(bitmap.m_height));
			Vector2 const clippedMin(std::max(position.x, content.m_mins.x), std::max(position.y, content.m_mins.y));
			Vector2 const clippedMax(
				std::min(position.x + size.x, content.m_maxs.x),
				std::min(position.y + size.y, content.m_maxs.y));
			if (clippedMax.x <= clippedMin.x || clippedMax.y <= clippedMin.y)
			{
				continue;
			}

			Rect2 target;
			target.m_position = clippedMin;
			target.m_size     = clippedMax - clippedMin;
			Rect2 source;
			source.m_position = texture->m_sourceRect.m_position + clippedMin - position;
			source.m_size     = target.m_size;
			if (atlas != texture->m_texture)
			{
				flushText();
				atlas = texture->m_texture;
			}
			IntVec2 const dimensions = atlas->GetDimensions();
			Vector2 const uvMin(source.m_position.x / dimensions.x, source.m_position.y / dimensions.y);
			Vector2 const uvMax((source.m_position.x + source.m_size.x) / dimensions.x,
				(source.m_position.y + source.m_size.y) / dimensions.y);
			AddVertsForAABB2D(vertices, indices, AABB2(target.m_position, target.m_position + target.m_size),
				textColor, uvMin, uvMax);
		}

		flushText();
	}

	if (m_caretVisible && m_editable && !m_disabled && HasFocus() && GetViewport()->IsWindowFocused())
	{
		float const cursorHeight =
			std::min(content.GetHeight(), static_cast<float>(std::max(1, m_themeCache.font_size)));
		float const cursorTop    = content.m_mins.y + (content.GetHeight() - cursorHeight) * 0.5f;
		float const x            = originX + GetColumnPosition(m_cursorColumn);
		drawClippedRect(
			AABB2(
				x,
				cursorTop,
				x + static_cast<float>(std::max(1, m_themeCache.caret_width)),
				cursorTop + cursorHeight),
			m_themeCache.caret_color);
	}
}

void LineEdit::OnNotification(int notification)
{
	switch (notification)
	{
	case Notification_Process:
		if (!HasFocus() || !m_editable || m_disabled || !IsVisibleInHierarchy() || GetViewport() == nullptr
			|| !GetViewport()->IsWindowFocused())
		{
			if (!m_caretVisible || m_caretBlinkTime != 0.f)
			{
				ResetCaretBlink();
			}

			break;
		}

		if (SceneTree* tree = GetSceneTree())
		{
			m_caretBlinkTime = std::fmod(m_caretBlinkTime + std::max(0.f, tree->GetDeltaSeconds()), 1.f);
			bool const visible = m_selecting || m_caretBlinkTime < 0.5f;
			if (visible != m_caretVisible)
			{
				m_caretVisible = visible;
				QueueRedraw();
			}
		}
		break;
	case Notification_MouseEnter:
		m_hovering = true;
		QueueRedraw();
		break;
	case Notification_MouseExit:
		m_hovering = false;
		QueueRedraw();
		break;
	case Notification_EnterTree:
		UpdateTextLayout();
		break;
	case Notification_Resized:
		EnsureCursorVisible();
		QueueRedraw();
		break;
	case Notification_FocusEnter:
		SetProcess(true);
		ResetCaretBlink();
		BeginEditing();
		break;
	case Notification_FocusExit:
		SetProcess(false);
		if (m_contextMenuOpen)
		{
			break;
		}
		Deselect();
		m_selecting = false;
		EndEditing(EditEndReason::FocusLost);
		break;
	case Notification_GuiInputCancelled:
	case Notification_ExitTree:
	case Notification_PreDelete:
		if (notification == Notification_GuiInputCancelled && m_contextMenuOpen)
		{
			break;
		}
		CloseContextMenu(false);
		if (notification != Notification_GuiInputCancelled)
		{
			SetProcess(false);
		}

		m_selecting = false;
		QueueRedraw();
		EndEditing();
		break;
	case Notification_VisibilityChanged:
		QueueRedraw();
		if (!IsVisibleInHierarchy())
		{
			CloseContextMenu(false);
			EndEditing();
		}

		break;
	case Notification_Draw:
	{
		Ref<ThemeStyleBox> style = m_disabled ? m_themeCache.disabled
											  : (!m_editable ? m_themeCache.read_only
															 : (m_hovering ? m_themeCache.hover : m_themeCache.normal));
		DrawThemeStyleBox(style, GetLocalRect());
		if (HasFocus())
		{
			DrawThemeStyleBox(m_themeCache.focus, GetLocalRect());
		}

		if (m_icon.IsValid())
		{
			float const side = static_cast<float>(m_themeCache.font_size);
			Rect2       target;
			target.m_position = Vector2(GetContentMargin(ThemeStyleBox::Side::Left), (GetSize().y - side) * 0.5f);
			target.m_size     = Vector2(side, side);
			Rect2 source;
			source.m_size = Vector2(m_icon->GetDimensions());
			DrawTextureRectRegion(m_icon, target, source, m_themeCache.font_placeholder_color);
		}

		DrawContent();
		break;
	}
	}
}
