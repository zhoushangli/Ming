#include "MingEngine/Engine/Render/SpriteSheet.hpp"

#include "MingEngine/Core/ErrorWarningAssert.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderContext.hpp"

// SpriteDefinition
SpriteDefinition::SpriteDefinition(
	SpriteSheet const& spriteSheet, int spriteIndex, Vector2 const& uvAtMins, Vector2 const& uvAtMaxs)
	: m_spriteSheet(spriteSheet), m_spriteIndex(spriteIndex), m_uvAtMins(uvAtMins), m_uvAtMaxs(uvAtMaxs)
{
}

void SpriteDefinition::GetUVs(Vector2& out_uvAtMins, Vector2& out_uvAtMaxs) const
{
	out_uvAtMins = m_uvAtMins;
	out_uvAtMaxs = m_uvAtMaxs;
}

AABB2 SpriteDefinition::GetUVs() const
{
	return AABB2(m_uvAtMins, m_uvAtMaxs);
}

SpriteSheet const& SpriteDefinition::GetSpriteSheet() const
{
	return m_spriteSheet;
}

RID SpriteDefinition::GetTexture() const
{
	return m_spriteSheet.GetTexture();
}

float SpriteDefinition::GetAspect() const
{
	// Calculate aspect ratio from UVs
	float width  = m_uvAtMaxs.x - m_uvAtMins.x;
	float height = m_uvAtMaxs.y - m_uvAtMins.y;
	return (height != 0.0f) ? (width / height) : 1.0f;
}

// SpriteSheet
SpriteSheet::SpriteSheet(RID colorTexture, IntVec2 const& dimension)
	: m_dimension(dimension), m_colorTexture(colorTexture)
{
	GUARANTEE_OR_DIE(ResolveTexture(m_colorTexture) != nullptr, "SpriteSheet requires a color texture");

	int numSprites = dimension.x * dimension.y;
	m_spriteDefs.reserve(numSprites);

	float cellWidth  = 1.0f / static_cast<float>(dimension.x);
	float cellHeight = 1.0f / static_cast<float>(dimension.y);

	float   texelWidth  = 1.0f / static_cast<float>(ResolveTexture(m_colorTexture)->GetDimensions().x);
	float   texelHeight = 1.0f / static_cast<float>(ResolveTexture(m_colorTexture)->GetDimensions().y);
	Vector2 texelOffset(texelWidth / 128.f, texelHeight / 128.f);

	for (int y = dimension.y - 1; y >= 0; --y)
	{
		for (int x = 0; x < dimension.x; ++x)
		{
			int     spriteIndex = y * dimension.x + x;
			Vector2 uvMins(cellWidth * x, cellHeight * y);
			Vector2 uvMaxs(cellWidth * (x + 1), cellHeight * (y + 1));
			uvMins += texelOffset;
			uvMaxs -= texelOffset;
			m_spriteDefs.emplace_back(*this, spriteIndex, uvMins, uvMaxs);
		}
	}
}

RID SpriteSheet::GetTexture() const
{
	return m_colorTexture;
}

int SpriteSheet::GetNumSprites() const
{
	return static_cast<int>(m_spriteDefs.size());
}

SpriteDefinition const& SpriteSheet::GetSpriteDef(int spriteIndex) const
{
	return m_spriteDefs[spriteIndex];
}

void SpriteSheet::GetSpriteUVs(Vector2& out_uvAtMins, Vector2& out_uvAtMaxs, int spriteIndex) const
{
	m_spriteDefs[spriteIndex].GetUVs(out_uvAtMins, out_uvAtMaxs);
}

AABB2 SpriteSheet::GetSpriteUVs(int spriteIndex) const
{
	return m_spriteDefs[spriteIndex].GetUVs();
}

AABB2 SpriteSheet::GetSpriteUVs(IntVec2& spriteCoords) const
{
	int spriteIndex = spriteCoords.y * m_dimension.x + spriteCoords.x;
	return m_spriteDefs[spriteIndex].GetUVs();
}

