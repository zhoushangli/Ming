#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Engine/Render/IndexBuffer.hpp"
#include "MingEngine/Scene/Resource/TextureResource.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"

#include <vector>

struct CanvasItemData
{
public:
	struct Command
	{
	public:
		enum Type
		{
			TYPE_RECT,
			TYPE_TRIANGLES,
		};

	public:
		virtual ~Command()
		{
			delete vertexBuffer;
			delete indexBuffer;
		}

	public:
		Type          type;
		VertexBuffer* vertexBuffer = nullptr;
		IndexBuffer*  indexBuffer  = nullptr;
		bool          isDirty      = true;
		bool          hasGeometry  = false;
		std::vector<unsigned int> uploadedIndices;
	};

	struct CommandRect : Command
	{
	public:
		CommandRect() { type = TYPE_RECT; }

	public:
		Rect2 rect;
		Color color           = Color::White;
		RID   texture         = RID::Invalid;
		RID   viewportTexture = RID::Invalid;
		bool  isTiling        = false;

		Rect2 sourceRect;
		bool  hasRegion = false;

		IntVec2 cachedTextureSize = IntVec2::Zero;
	};

	struct CommandTriangles : Command
	{
	public:
		CommandTriangles() { type = TYPE_TRIANGLES; }

	public:
		std::vector<Vertex>       vertices;
		std::vector<unsigned int> indices;
		Ref<TextureResource>      texture;
	};

public:
	CanvasItemData() = default;

	~CanvasItemData() { ClearCommands(); }

	CanvasItemData(CanvasItemData const&)            = delete;
	CanvasItemData& operator=(CanvasItemData const&) = delete;

	void ClearCommands()
	{
		for (Command* command : m_commands)
		{
			delete command;
		}

		m_commands.clear();
	}

public:
	bool    m_clipChildren     = false;
	Vector2 m_childrenClipSize = Vector2::Zero;
	bool    m_clipContents     = false;
	Vector2 m_clipSize         = Vector2::Zero;

	RID              m_viewport = RID::Invalid;
	RID              m_parent   = RID::Invalid;
	RID              m_layer    = RID::Invalid;
	std::vector<RID> m_children;

	Vector2               m_position = Vector2::Zero;
	Ref<MaterialResource> m_material;
	TextureFilter         m_textureFilter = TextureFilter::Inherit;
	TextureRepeat         m_textureRepeat = TextureRepeat::Inherit;
	bool                  m_visible       = true;
	std::vector<Command*> m_commands;

	Vector2 m_cachedPosition = Vector2::Zero;
	AABB2 m_cachedClip;
	bool m_cachedHasClip = false;
	bool m_geometryStateValid = false;
};

struct CanvasLayerData
{
public:
	CanvasLayerData()  = default;
	~CanvasLayerData() = default;

public:
	RID              m_viewport = RID::Invalid;
	std::vector<RID> m_children;
};

struct Viewport2DData
{
	std::vector<RID> m_canvasLayers;
};
