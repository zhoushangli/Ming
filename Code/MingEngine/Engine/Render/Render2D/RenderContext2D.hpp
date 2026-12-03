#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"

#include <vector>

struct CanvasItemData
{
public:
	struct Command
	{
		enum Type
		{
			TYPE_RECT,
			TYPE_TRIANGLES,
		};

		Type          type;
		VertexBuffer* vertexBuffer = nullptr;

		virtual ~Command() { delete vertexBuffer; }
	};

	struct CommandRect : Command
	{
		Rect2 rect;
		Color color           = Color::White;
		RID   texture         = RID::Invalid;
		RID   viewportTexture = RID::Invalid;
		bool  isTiling        = false;

		Rect2 sourceRect;
		bool  hasRegion = false;

		CommandRect() { type = TYPE_RECT; }
	};

	struct CommandTriangles : Command
	{
		CommandTriangles() { type = TYPE_TRIANGLES; }

		std::vector<Vertex> vertices;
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
	std::vector<VertexBuffer*> m_batchBuffers;
};
