#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/IntVec2.hpp"

#include <string>
#include <vector>

#include "MingEngine/Core/Render/RID.hpp"

class SpriteSheet;

class SpriteDefinition
{
public:
	explicit SpriteDefinition(
		SpriteSheet const& spriteSheet, int spriteIndex, Vector2 const& uvAtMins, Vector2 const& uvAtMaxs);

	void               GetUVs(Vector2& out_uvAtMins, Vector2& out_uvAtMaxs) const;
	AABB2              GetUVs() const;
	SpriteSheet const& GetSpriteSheet() const;
	RID        GetTexture() const;
	float              GetAspect() const;

protected:
	SpriteSheet const& m_spriteSheet;
	int                m_spriteIndex = -1;
	Vector2            m_uvAtMins    = Vector2::Zero;
	Vector2            m_uvAtMaxs    = Vector2::One;
};

class SpriteSheet
{
public:
	explicit SpriteSheet(RID colorTexture, IntVec2 const& dimension);

	RID             GetTexture() const;
	int                     GetNumSprites() const;
	SpriteDefinition const& GetSpriteDef(int spriteIndex) const;
	void                    GetSpriteUVs(Vector2& out_uvAtMins, Vector2& out_uvAtMaxs, int spriteIndex) const;
	AABB2                   GetSpriteUVs(int spriteIndex) const;
	AABB2                   GetSpriteUVs(IntVec2& spriteCoords) const;

protected:
	IntVec2                       m_dimension;
	RID                   m_colorTexture = RID::Invalid;
	std::vector<SpriteDefinition> m_spriteDefs;
};
