#pragma once

#include "MingEngine/Engine/Render/TextServer.hpp"
#include "MingEngine/Scene/GUI/Control.hpp"
#include "MingEngine/Scene/Resource/FontResource.hpp"

#include <functional>

class Button;
class PanelContainer;
class VBoxContainer;

class LineEdit : public Control
{
	MCLASS(LineEdit, Control);

public:
	enum class EditEndReason
	{
		Submitted,
		Cancelled,
		FocusLost,
		Interrupted
	};

private:
	struct ThemeCache
	{
		Ref<FontResource>  font;
		int                font_size       = 16;
		int                minimum_height  = 0;
		int                caret_width     = 1;
		int                icon_separation = 8;
		Color              font_color;
		Color              font_read_only_color;
		Color              font_disabled_color;
		Color              font_placeholder_color;
		Color              selection_color;
		Color              caret_color;
		Ref<ThemeStyleBox> normal;
		Ref<ThemeStyleBox> hover;
		Ref<ThemeStyleBox> read_only;
		Ref<ThemeStyleBox> disabled;
		Ref<ThemeStyleBox> focus;
	};

public:
	LineEdit();
	~LineEdit() override;

	String const& GetText() const { return m_text; }
	String const& GetPlaceholder() const { return m_placeholder; }

	Ref<FontResource> GetFont() const { return m_themeCache.font; }
	int               GetFontSize() const { return m_themeCache.font_size; }
	Vector2           GetPadding() const;
	Vector2           GetInternalMinimumSize() const override;
	AABB2             GetContentRect() const;

	bool        IsEditable() const { return m_editable; }
	bool        IsDisabled() const override { return m_disabled; }
	bool        IsEditing() const { return m_editing; }
	CursorShape GetCursorShape(Vector2 const& localPosition) const override;

	int GetCursorColumn() const { return m_cursorColumn; }
	// Return the nonnegative pixel distance subtracted from text positions when drawing.
	// e.g. A text position of 200 with an offset of 150 appears 50 pixels into the content area.
	float GetScrollOffset() const { return m_scrollOffset; }

	bool   HasSelection() const { return m_selectionAnchor != m_cursorColumn; }
	int    GetSelectionFromColumn() const;
	int    GetSelectionToColumn() const;
	String GetSelectedText() const;

	bool HasUndo() const;
	bool HasRedo() const;

	// Set filtered single-line content, reset editing state, and leave the change callback silent.
	// e.g. SetText(U"Name\n") stores U"Name" with the cursor at column zero.
	void SetText(String const& text);
	void SetPlaceholder(String const& text);
	void SetIcon(Ref<TextureResource> const& icon);

	void SetFont(Ref<FontResource> const& font);
	void SetFontSize(int fontSize);
	void SetPadding(Vector2 const& padding);
	void RemovePaddingOverride();
	void SetMinimumCharacterWidth(int width);

	void SetEditable(bool editable);
	void SetDisabled(bool disabled);

	void SetCursorColumn(int column);

	void SetTextChangedCallback(std::function<void(String const&)> callback)
	{
		m_textChangedCallback = std::move(callback);
	}
	void SetEditingStartedCallback(std::function<void(String const&)> callback)
	{
		m_editingStartedCallback = std::move(callback);
	}
	void SetEditingEndedCallback(std::function<void(String const&, EditEndReason)> callback)
	{
		m_editingEndedCallback = std::move(callback);
	}

	// End the active edit before notifying its owner, without changing text or focus.
	// e.g. EndEditing() interrupts an edit before rebinding this field to another object.
	void EndEditing(EditEndReason reason = EditEndReason::Interrupted);

	// Keep from as the selection anchor and move the cursor to to, clamping both to the text.
	// e.g. Select(4, 1) selects columns [1, 4) with the cursor at column one.
	void Select(int from, int to);
	void SelectAll();
	void Deselect();

	void CopyText();
	void CutText();
	void PasteText();

	void Undo();
	void Redo();

	bool GuiInput(InputEvent const& event) override;

protected:
	static void BindMethods();

	void OnThemeChanged() override;
	void OnNotification(int notification);

private:
	int   GetColumnAtPosition(float localX) const;
	float GetColumnPosition(int column) const;
	float GetContentMargin(ThemeStyleBox::Side side) const;

	static bool   IsTextCodepoint(char32_t codepoint);
	static String FilterText(String const& text);

	bool BeginEditing();
	void RestoreEditState(String const& text, int cursorColumn, float scrollOffset);
	void EmitTextChanged();

	void MoveCursor(int column, bool select);
	void ReplaceSelection(String const& text);
	int GetWordColumn(int column, bool right) const;
	void SelectWord(int column);
	void OpenContextMenu(Vector2 const& position);
	void CloseContextMenu(bool restoreFocus = true);
	void HandleContextMenuKey(InputEvent const& event);

	void UpdateTextLayout();
	void EnsureCursorVisible();
	void ResetCaretBlink();
	void DrawContent();

private:
	String                                            m_text;
	String                                            m_placeholder;
	Ref<TextureResource>                              m_icon;
	ThemeCache                                        m_themeCache;
	TextLine                                          m_line;
	TextLine                                          m_placeholderLine;
	Vector2                                           m_padding               = Vector2::Zero;
	bool                                              m_hasPaddingOverride    = false;
	bool                                              m_hovering              = false;
	int                                               m_minimumCharacterWidth = 8;
	int                                               m_cursorColumn          = 0;
	int                                               m_selectionAnchor       = 0;
	float                                             m_scrollOffset          = 0.f;
	bool                                              m_editable              = true;
	bool                                              m_disabled              = false;
	bool                                              m_selecting             = false;
	bool                                              m_editing               = false;
	bool                                              m_caretVisible          = true;
	float                                             m_caretBlinkTime        = 0.f;
	uint64_t                                          m_editVersion           = 0;
	double                                            m_lastClickTime         = -1.0;
	Vector2                                           m_lastClickPosition     = Vector2::Zero;
	int                                               m_clickCount            = 0;
	ObjectID                                          m_contextMenuID         = ObjectID::Invalid;
	PanelContainer*                                   m_contextPanel          = nullptr;
	VBoxContainer*                                    m_contextContent        = nullptr;
	std::vector<Button*>                              m_contextButtons;
	int                                               m_contextActive         = -1;
	bool                                              m_contextMenuOpen       = false;
	std::function<void(String const&)>                m_textChangedCallback;
	std::function<void(String const&)>                m_editingStartedCallback;
	std::function<void(String const&, EditEndReason)> m_editingEndedCallback;
};
