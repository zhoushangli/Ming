#include "MingEngine/Engine/Render/DebugObject.hpp"

#include "MingEngine/Core/Math/MathUtils.hpp"
#include "MingEngine/Core/Render/VertexUtils.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"
#include "MingEngine/Engine/Render/TextServer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

DebugObject::~DebugObject()
{
	Release();
}

DebugObject::DebugObject(DebugObject&& other) noexcept
{
	*this = std::move(other);
}

DebugObject& DebugObject::operator=(DebugObject&& other) noexcept
{
	if (this == &other)
	{
		return *this;
	}

	Release();
	type = other.type;
	mode = other.mode;
	target = other.target;
	totalDuration = other.totalDuration;
	remainingDuration = other.remainingDuration;
	startColor = other.startColor;
	endColor = other.endColor;
	start = other.start;
	end = other.end;
	center = other.center;
	radius = other.radius;
	transform = other.transform;
	text = std::move(other.text);
	textHeight = other.textHeight;
	alignment = other.alignment;
	screenBox = other.screenBox;
	verts = std::move(other.verts);
	m_server = std::exchange(other.m_server, nullptr);
	m_parts.swap(other.m_parts);
	m_canvasItem = std::exchange(other.m_canvasItem, RID::Invalid);
	m_lastColor = other.m_lastColor;
	m_lastMessageLine = other.m_lastMessageLine;
	m_prepared = std::exchange(other.m_prepared, false);
	return *this;
}

void DebugObject::Release()
{
	if (m_server != nullptr)
	{
		for (RenderPart const& part : m_parts)
		{
			m_server->Instance3DFree(part.instance);
		}

		if (m_canvasItem.IsValid())
		{
			m_server->CanvasItemFree(m_canvasItem);
		}
	}

	m_parts.clear();
	m_canvasItem = RID::Invalid;
	m_server = nullptr;
	m_prepared = false;
}

Color DebugObject::GetCurrentColor() const
{
	if (totalDuration <= 0.f)
	{
		return startColor;
	}

	float const t = Math::GetClamped(1.f - remainingDuration / totalDuration, 0.f, 1.f);
	return Math::Interpolate(startColor, endColor, t);
}

bool DebugObject::IsScreenObject() const
{
	return type == DebugObjectType::SCREEN_TEXT || type == DebugObjectType::MESSAGE;
}

bool DebugObject::IsWireframe() const
{
	switch (type)
	{
	case DebugObjectType::WORLD_WIRE_SPHERE:
	case DebugObjectType::WORLD_WIRE_CYLINDER:
	case DebugObjectType::WORLD_WIRE_CAPSULE:
	case DebugObjectType::WORLD_WIRE_ARROW:
	case DebugObjectType::WORLD_WIRE_AABB:
		return true;
	default:
		return false;
	}
}

void DebugObject::AddMesh(std::vector<Vertex> const& vertices, Ref<TextureResource> const& texture)
{
	if (vertices.empty())
	{
		return;
	}

	auto mesh = CreateRef<MeshResource>();
	mesh->m_vertexStride = sizeof(Vertex);
	mesh->m_vertexCount = static_cast<uint32_t>(vertices.size());
	mesh->m_vertices.resize(vertices.size() * sizeof(Vertex));
	std::memcpy(mesh->m_vertices.data(), vertices.data(), mesh->m_vertices.size());
	mesh->m_indexCount = mesh->m_vertexCount;
	mesh->m_indices.resize(vertices.size() * sizeof(uint32_t));
	for (uint32_t index = 0; index < mesh->m_indexCount; ++index)
	{
		std::memcpy(mesh->m_indices.data() + index * sizeof(uint32_t), &index, sizeof(uint32_t));
	}

	mesh->InitGPUResources();

	int const count = mode == DebugRenderMode::X_RAY ? 2 : 1;
	for (int index = 0; index < count; ++index)
	{
		bool const throughGeometry = mode == DebugRenderMode::X_RAY && index == 0;
		ShaderConfig config;
		config.m_blendMode = BlendMode::ALPHA;
		config.m_depthMode = mode == DebugRenderMode::ALWAYS || throughGeometry
			? DepthMode::DISABLED : DepthMode::READ_ONLY_LESS_EQUAL;
		config.m_rasterizerMode = IsWireframe() ? RasterizerMode::WIREFRAME_CULL_NONE : RasterizerMode::SOLID_CULL_NONE;
		auto material = CreateRef<ShaderMaterial>();
		material->SetShaderResource(m_server->GetBuiltinShaderResource("DebugUnlit", BuiltinShaders::DefaultUnlit, config));
		if (texture.IsValid())
		{
			material->SetShaderParameter("diffuse_texture", Variant::FromRef(texture.Get()));
		}

		RID const instance = m_server->Instance3DCreate();
		m_server->Instance3DSetBase(instance, mesh->GetMeshRID());
		m_server->Instance3DSetMaterialOverride(instance, material);
		m_server->Instance3DSetScenario(instance, target);
		m_server->Instance3DSetRenderPass(instance, RenderRequestPass::Transparent);
		m_server->Instance3DSetRenderPriority(instance, throughGeometry ? 0 : 1);
		m_parts.push_back({mesh, material, instance, throughGeometry});
	}
}

void DebugObject::SetVisible(bool visible)
{
	if (m_server == nullptr)
	{
		return;
	}

	for (RenderPart const& part : m_parts)
	{
		m_server->Instance3DSetVisible(part.instance, visible);
	}

	if (m_canvasItem.IsValid())
	{
		m_server->CanvasItemSetVisible(m_canvasItem, visible);
	}
}

void DebugObject::BuildText(RID font, int messageLine)
{
	TextServer* textServer = g_engine != nullptr ? g_engine->m_textServer : nullptr;
	if (textServer == nullptr || !font.IsValid() || textHeight <= 0.f)
	{
		return;
	}

	bool const screen = IsScreenObject();
	int const fontSize = screen ? std::max(1, static_cast<int>(std::ceil(textHeight))) : 48;
	auto const lines = textServer->GetTextLines(font, String(text), static_cast<float>(fontSize), 0.f, AutowrapMode::Off);
	float width = 0.f;
	float height = 0.f;
	for (TextLine const& line : lines)
	{
		width = std::max(width, line.m_width);
		height += std::abs(line.m_config.m_ascent) + std::abs(line.m_config.m_descent);
	}

	if (height <= 0.f)
	{
		return;
	}

	AABB2 box = screenBox;
	if (type == DebugObjectType::MESSAGE)
	{
		float const top = (textHeight + 2.f) * static_cast<float>(messageLine);
		box = AABB2(Vector2(10.f, top), Vector2(1000.f, top + textHeight));
	}

	float scale = textHeight / fontSize;
	if (screen)
	{
		scale = std::min(scale, std::max(0.f, box.GetHeight()) / height);
		if (width > 0.f)
		{
			scale = std::min(scale, std::max(0.f, box.GetWidth()) / width);
		}
	}

	Vector2 const dimensions(width * scale, height * scale);
	Vector2 const origin = screen ? box.m_mins + (box.m_maxs - box.m_mins - dimensions) * alignment
		: Vector2(-dimensions.x * alignment.x, -dimensions.y * (1.f - alignment.y));
	float y = 0.f;
	for (TextLine const& line : lines)
	{
		for (TextLineGlyph const& glyph : line.m_glyphs)
		{
			GlyphTexture const* texture = textServer->GetOrCreateGlyphTexture(font, glyph.m_glyphIndex, fontSize);
			if (texture == nullptr || !texture->m_texture.IsValid())
			{
				continue;
			}

			GlyphImage const& bitmap = texture->m_bitmap;
			Vector2 const position = origin + Vector2(glyph.m_posX + bitmap.m_offsetX,
				y + line.m_config.m_ascent + bitmap.m_offsetY) * scale;
			Vector2 const size = Vector2(static_cast<float>(bitmap.m_width), static_cast<float>(bitmap.m_height)) * scale;
			if (screen)
			{
				m_server->CanvasItemAddTextureRectRegion(m_canvasItem, texture->m_texture->GetTextureRID(),
					Rect2{position, size}, texture->m_sourceRect, GetCurrentColor());
			}
			else
			{
				auto point = [&](float x, float top)
				{
					return transform.TransformPosition3D(Vector3(0.f, x, -top));
				};
				Vector3 const a = point(position.x, position.y);
				Vector3 const b = point(position.x + size.x, position.y);
				Vector3 const c = point(position.x + size.x, position.y + size.y);
				Vector3 const d = point(position.x, position.y + size.y);
				IntVec2 const atlasSize = texture->m_texture->GetDimensions();
				Vector2 const uvMin(texture->m_sourceRect.m_position.x / atlasSize.x, texture->m_sourceRect.m_position.y / atlasSize.y);
				Vector2 const uvMax((texture->m_sourceRect.m_position.x + texture->m_sourceRect.m_size.x) / atlasSize.x,
					(texture->m_sourceRect.m_position.y + texture->m_sourceRect.m_size.y) / atlasSize.y);
				std::vector<Vertex> vertices = {
					Vertex(a, Color::White, uvMin), Vertex(b, Color::White, Vector2(uvMax.x, uvMin.y)),
					Vertex(c, Color::White, uvMax), Vertex(a, Color::White, uvMin),
					Vertex(c, Color::White, uvMax), Vertex(d, Color::White, Vector2(uvMin.x, uvMax.y))};
				AddMesh(vertices, texture->m_texture);
			}
		}

		y += std::abs(line.m_config.m_ascent) + std::abs(line.m_config.m_descent);
	}
}

void DebugObject::UpdateRenderData(RenderServer& server, RID font, RID layer, int messageLine, bool visible)
{
	m_server = &server;
	Color const color = GetCurrentColor();
	if (IsScreenObject())
	{
		if (!m_canvasItem.IsValid())
		{
			m_canvasItem = server.CanvasItemCreate();
			server.CanvasItemSetViewport(m_canvasItem, target);
			server.CanvasLayerAddChild(layer, m_canvasItem);
			server.CanvasItemSetTextureFilter(m_canvasItem, TextureFilter::Linear);
		}

		if (!m_prepared || !(color == m_lastColor) || messageLine != m_lastMessageLine)
		{
			server.CanvasItemClear(m_canvasItem);
			BuildText(font, messageLine);
		}
	}
	else if (!m_prepared)
	{
		if (type == DebugObjectType::WORLD_TEXT)
		{
			BuildText(font, messageLine);
		}
		else
		{
			if (type != DebugObjectType::WORLD_GRID)
			{
				for (Vertex& vertex : verts)
				{
					vertex.m_color = Color::White;
				}
			}

			AddMesh(verts);
		}
	}

	for (RenderPart& part : m_parts)
	{
		Color tint = color;
		if (part.throughGeometry)
		{
			tint.a *= 0.35f;
		}

		part.material->SetShaderParameter("tint", tint);
	}

	SetVisible(visible);
	m_lastColor = color;
	m_lastMessageLine = messageLine;
	m_prepared = true;
}
