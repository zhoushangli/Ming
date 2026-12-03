#pragma once

#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/Matrix4x4.hpp"
#include "MingEngine/Scene/Resource/MeshResource.hpp"
#include "MingEngine/Scene/Resource/ShaderMaterial.hpp"

class RenderServer;

enum class DebugRenderMode
{
	ALWAYS,
	USE_DEPTH,
	X_RAY,
};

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
private:
	struct RenderPart
	{
		Ref<MeshResource> mesh;
		Ref<ShaderMaterial> material;
		RID instance = RID::Invalid;
		bool throughGeometry = false;
	};

public:
	DebugObject() = default;
	~DebugObject();

	DebugObject(DebugObject const&) = delete;
	DebugObject& operator=(DebugObject const&) = delete;
	DebugObject(DebugObject&& other) noexcept;
	DebugObject& operator=(DebugObject&& other) noexcept;

	void UpdateRenderData(RenderServer& server, RID font, RID layer, int messageLine, bool visible);
	void SetVisible(bool visible);
	Color GetCurrentColor() const;
	bool IsScreenObject() const;

private:
	void Release();
	void AddMesh(std::vector<Vertex> const& vertices, Ref<TextureResource> const& texture = {});
	void BuildText(RID font, int messageLine);
	bool IsWireframe() const;

public:
	DebugObjectType type = DebugObjectType::WORLD_SPHERE;
	DebugRenderMode mode = DebugRenderMode::USE_DEPTH;
	RID target = RID::Invalid;

	float totalDuration = 0.f;
	float remainingDuration = 0.f;
	Color startColor = Color::White;
	Color endColor = Color::White;

	Vector3 start = Vector3::Zero;
	Vector3 end = Vector3::Zero;
	Vector3 center = Vector3::Zero;
	float radius = 0.f;
	Matrix4x4 transform;

	std::string text;
	float textHeight = 0.f;
	Vector2 alignment = Vector2(0.5f, 0.5f);
	AABB2 screenBox;
	std::vector<Vertex> verts;

private:
	RenderServer* m_server = nullptr;
	std::vector<RenderPart> m_parts;
	RID m_canvasItem = RID::Invalid;
	Color m_lastColor;
	int m_lastMessageLine = -1;
	bool m_prepared = false;
};
