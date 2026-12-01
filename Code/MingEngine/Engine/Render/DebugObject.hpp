#pragma once

#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"

class BitmapFont;
struct TextureData;
class RenderServer;
class VertexBuffer;

enum class DebugObjectType
{
	WORLD_SPHERE,
	WORLD_WIRE_SPHERE,
	WORLD_CYLINDER,
	WORLD_WIRE_CYLINDER,
	WORLD_CAPSULE,
	WORLD_WIRE_CAPSULE,
	WORLD_ARROW,
	WORLD_WIRE_ARROW,
	WORLD_AABB,
	WORLD_WIRE_AABB,
	WORLD_TEXT,
	WORLD_GRID,
	SCREEN_TEXT,
	MESSAGE
};

class DebugObject
{
public:
	DebugObject() = default;
	~DebugObject();

	DebugObject(DebugObject const&)            = delete;
	DebugObject& operator=(DebugObject const&) = delete;
	DebugObject(DebugObject&& other) noexcept;
	DebugObject& operator=(DebugObject&& other) noexcept;

	void          CreateVertexBuffer(RenderServer& server);
	DebugObject   Clone(RenderServer& server) const;
	void          UpdateRenderData(RenderServer& server, BitmapFont* font, int messageLine = -1);
	RenderRequest SubmitRenderRequest() const;
	Color         GetCurrentColor() const;
	bool          IsScreenObject() const;

private:
	void UploadVertices(RenderServer& server, std::vector<Vertex> const& vertices);
	bool UsesUniformColor() const;

public:
	DebugObjectType type = DebugObjectType::WORLD_SPHERE;
	DebugRenderMode mode = DebugRenderMode::USE_DEPTH;

	float totalDuration     = 0.f;
	float remainingDuration = 0.f;

	Color startColor = Color::White;
	Color endColor   = Color::White;

	Vector3 start  = Vector3::Zero;
	Vector3 end    = Vector3::Zero;
	Vector3 center = Vector3::Zero;
	float   radius = 0.f;

	Matrix4x4 transform;

	std::string text;
	float       textHeight = 0.f;
	Vector2     alignment  = Vector2(0.5f, 0.5f);
	AABB2       screenBox;

	std::vector<Vertex> verts;
	VertexBuffer*       vertexBuffer = nullptr;

private:
	RID         m_texture = RID::Invalid;
	Ref<ShaderResource> m_shaderResource;
};
