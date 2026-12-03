#pragma once

#include "MingEngine/Core/Object/Object.hpp"

#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/String.hpp"
#include "MingEngine/Scene/Resource/TextureResource.hpp"

#include <cstdint>
#include <vector>

enum class TextOverrunBehavior
{
	TrimNothing,
	TrimCharacters,
	EllipsisAlways
};

enum class AutowrapMode
{
	Off,
	WordSmart
};

struct TextLineConfig
{
	float m_ascent  = 0.0f;
	float m_descent = 0.0f;
	float m_lineGap = 0.0f;
};

struct TextLineGlyph
{
	char32_t m_codePoint  = U'\0';
	int      m_glyphIndex = 0;
	float    m_posX       = 0.0f;
	float    m_advance    = 0.0f;
};

struct TextLine
{
	std::vector<TextLineGlyph> m_glyphs;
	TextLineConfig             m_config;
	float                      m_width = 0.0f;
};

struct GlyphImage
{
	std::vector<uint8_t> m_pixels;
	int                  m_width   = 0;
	int                  m_height  = 0;
	int                  m_offsetX = 0;
	int                  m_offsetY = 0;
};

struct GlyphTexture
{
	GlyphImage           m_bitmap;
	Ref<TextureResource> m_texture;
	Rect2                m_sourceRect;
};

struct FontData;

class TextServer : public Object
{
public:
	TextServer();
	~TextServer();

	TextServer(TextServer const&)            = delete;
	TextServer& operator=(TextServer const&) = delete;

	// Return a cached glyph, rasterizing and uploading it on the first request.
	// e.g. GetCachedGlyph(fontRID, glyphIndex, 16)
	GlyphTexture const* GetOrCreateGlyphTexture(RID font, int glyphIndex, int fontSize);

	// Load TTF bytes with either total glyph height or CSS-compatible em pixel sizing.
	// e.g. CreateFont(bytes, true) makes size 12 use a 12-pixel em square.
	RID  CreateFont(std::vector<uint8_t> bytes, bool sizeInEm = false);
	void FreeFont(RID font);

	int                   GetGlyphIndex(RID font, char32_t codePoint) const;
	TextLineConfig        GetFontMetrics(RID font, float pixelHeight) const;
	TextLine              GetTextLine(RID font, String const& text, float pixelHeight) const;
	// Return word start/end column pairs, excluding surrounding whitespace.
	// e.g. GetWordBreaks("one two") returns { 0, 3, 4, 7 }.
	static std::vector<int> GetWordBreaks(String const& text);
	std::vector<TextLine> GetTextLines(
		RID font, String const& text, float pixelHeight, float width, AutowrapMode wrap) const;
	TextLine TrimTextLine(
		RID font, TextLine const& line, float pixelHeight, float width, TextOverrunBehavior behavior) const;
	GlyphImage RasterizeGlyph(RID font, int glyphIndex, float pixelHeight) const;

private:
	RIDOwner<FontData> m_fontOwner;
};
