#include <algorithm>
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Render/DebugObject.hpp"

#include "MingEngine/Core/Math/MathUtils.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Core/Render/VertexUtils.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

using namespace Math;

namespace
{
DebugObject MakeDebugObject(
	DebugObjectType type,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode = DebugRenderMode::USE_DEPTH)
{
	DebugObject object;
	object.type              = type;
	object.mode              = mode;
	object.totalDuration     = duration;
	object.remainingDuration = duration;
	object.startColor        = startColor;
	object.endColor          = endColor;
	return object;
}

DebugObject MakeWorldSphereObject(
	DebugObjectType type,
	Vector3 const&  center,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	DebugObject object = MakeDebugObject(type, duration, startColor, endColor, mode);
	object.center      = center;
	object.radius      = radius;
	AddVertsForSphere3D(object.verts, center, radius, startColor);
	return object;
}

DebugObject MakeWorldCylinderObject(
	DebugObjectType type,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	DebugObject object = MakeDebugObject(type, duration, startColor, endColor, mode);
	object.start       = start;
	object.end         = end;
	object.radius      = radius;
	AddVertsForCylinder3D(object.verts, start, end, radius, startColor);
	return object;
}

DebugObject MakeWorldCapsuleObject(
	DebugObjectType type,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	DebugObject object = MakeDebugObject(type, duration, startColor, endColor, mode);
	object.start       = start;
	object.end         = end;
	object.radius      = radius;
	AddVertsForCapsule3D(object.verts, start, end, radius, startColor);
	return object;
}

DebugObject MakeWorldArrowObject(
	DebugObjectType type,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	DebugObject object = MakeDebugObject(type, duration, startColor, endColor, mode);
	object.start       = start;
	object.end         = end;
	object.radius      = radius;
	AddVertsForArrow3D(object.verts, start, end, radius, startColor);
	return object;
}

DebugObject MakeWorldAABBObject(
	DebugObjectType  type,
	AABB3 const&     bounds,
	Matrix4x4 const& transform,
	float            duration,
	Color const&     startColor,
	Color const&     endColor,
	DebugRenderMode  mode)
{
	DebugObject object = MakeDebugObject(type, duration, startColor, endColor, mode);
	object.transform   = transform;
	AddVertsForAABB3D(object.verts, bounds, startColor);
	TransformVertexArray3D(object.verts, transform);
	return object;
}

void UpdateDebugObjectLifetimes(std::vector<DebugObject>& objects, float deltaSeconds)
{
	for (int i = (int)objects.size() - 1; i >= 0; --i)
	{
		DebugObject& obj = objects[i];

		if (obj.totalDuration < 0.f)
		{
			continue;
		}

		obj.remainingDuration -= deltaSeconds;

		if (obj.remainingDuration <= 0.f)
		{
			objects.erase(objects.begin() + i);
		}
	}
}
} // namespace

DebugGizmos::~DebugGizmos()
{
	Shutdown();
}

void DebugGizmos::Startup(RenderServer& server)
{
	Shutdown();
	m_renderServer = &server;
	m_isVisible    = true;
}

void DebugGizmos::Shutdown()
{
	Clear();
	m_font         = {};
	m_renderServer = nullptr;
}

void DebugGizmos::EndFrame(float deltaSeconds)
{
	UpdateDebugObjectLifetimes(m_debugObjects, std::max(0.f, deltaSeconds));
}

void DebugGizmos::SetVisible()
{
	SetVisibility(true);
}

void DebugGizmos::SetHidden()
{
	SetVisibility(false);
}

void DebugGizmos::SetVisibility(bool visible)
{
	m_isVisible = visible;
	for (DebugObject& object : m_debugObjects)
	{
		object.SetVisible(visible);
	}
}

void DebugGizmos::Clear()
{
	m_debugObjects.clear();
	if (m_renderServer != nullptr)
	{
		for (auto const& entry : m_canvasLayers)
		{
			m_renderServer->CanvasLayerFree(entry.second);
		}
	}

	m_canvasLayers.clear();
}

void DebugGizmos::ClearScenario(RID scenario)
{
	m_debugObjects.erase(
		std::remove_if(
			m_debugObjects.begin(),
			m_debugObjects.end(),
			[scenario](DebugObject const& object)
			{
				return !object.IsScreenObject() && object.target == scenario;
			}),
		m_debugObjects.end());
}

void DebugGizmos::ClearViewport(RID viewport)
{
	m_debugObjects.erase(
		std::remove_if(
			m_debugObjects.begin(),
			m_debugObjects.end(),
			[viewport](DebugObject const& object)
			{
				return object.IsScreenObject() && object.target == viewport;
			}),
		m_debugObjects.end());
	auto found = m_canvasLayers.find(viewport);
	if (found != m_canvasLayers.end())
	{
		m_renderServer->CanvasLayerFree(found->second);
		m_canvasLayers.erase(found);
	}
}

void DebugGizmos::AddDebugObject(RID target, DebugObject&& object)
{
	if (m_renderServer == nullptr || !target.IsValid())
	{
		return;
	}

	object.target = target;
	m_debugObjects.emplace_back(std::move(object));
}

void DebugGizmos::PrepareRenderData()
{
	if (m_renderServer == nullptr)
	{
		return;
	}

	std::map<RID, int> messageLines;
	for (auto it = m_debugObjects.rbegin(); it != m_debugObjects.rend(); ++it)
	{
		DebugObject& object = *it;
		RID          layer  = RID::Invalid;
		if (object.IsScreenObject())
		{
			auto found = m_canvasLayers.find(object.target);
			if (found == m_canvasLayers.end())
			{
				layer = m_renderServer->CanvasLayerCreate();
				m_renderServer->CanvasLayerSetViewport(layer, object.target);
				m_canvasLayers.emplace(object.target, layer);
			}
			else
			{
				layer = found->second;
			}
		}

		if ((object.IsScreenObject() || object.type == DebugObjectType::WORLD_TEXT) && !m_font.IsValid())
		{
			m_font = FontResource::CreateDefault();
		}

		int line = object.type == DebugObjectType::MESSAGE ? messageLines[object.target]++ : -1;
		object.UpdateRenderData(
			*m_renderServer,
			m_font.IsValid() ? m_font->GetFontRID() : RID::Invalid,
			layer,
			line,
			m_isVisible);
	}
}

void DebugGizmos::AddWorldSphere(
	RID             scenario,
	Vector3 const&  center,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldSphereObject(DebugObjectType::WORLD_SPHERE, center, radius, duration, startColor, endColor, mode));
}

void DebugGizmos::AddWorldWireSphere(
	RID             scenario,
	Vector3 const&  center,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldSphereObject(
			DebugObjectType::WORLD_WIRE_SPHERE,
			center,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldCylinder(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldCylinderObject(
			DebugObjectType::WORLD_CYLINDER,
			start,
			end,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldWireCylinder(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldCylinderObject(
			DebugObjectType::WORLD_WIRE_CYLINDER,
			start,
			end,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldWireCylinder(
	RID scenario, CylinderZ3 const& cylinder, Color const& color, float duration, DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldCylinderObject(
			DebugObjectType::WORLD_WIRE_CYLINDER,
			Vector3(cylinder.m_centerXY.x, cylinder.m_centerXY.y, cylinder.m_minMaxZ.m_min),
			Vector3(cylinder.m_centerXY.x, cylinder.m_centerXY.y, cylinder.m_minMaxZ.m_max),
			cylinder.m_radius,
			duration,
			color,
			color,
			mode));
}

void DebugGizmos::AddWorldAABB(
	RID             scenario,
	AABB3 const&    bounds,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldAABBObject(
			DebugObjectType::WORLD_AABB,
			bounds,
			Matrix4x4::Identity,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldAABB(
	RID              scenario,
	AABB3 const&     bounds,
	Matrix4x4 const& transform,
	float            duration,
	Color const&     startColor,
	Color const&     endColor,
	DebugRenderMode  mode)
{
	AddDebugObject(
		scenario,
		MakeWorldAABBObject(DebugObjectType::WORLD_AABB, bounds, transform, duration, startColor, endColor, mode));
}

void DebugGizmos::AddWorldWireAABB(
	RID             scenario,
	AABB3 const&    bounds,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldAABBObject(
			DebugObjectType::WORLD_WIRE_AABB,
			bounds,
			Matrix4x4::Identity,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldWireAABB(
	RID              scenario,
	AABB3 const&     bounds,
	Matrix4x4 const& transform,
	float            duration,
	Color const&     startColor,
	Color const&     endColor,
	DebugRenderMode  mode)
{
	AddDebugObject(
		scenario,
		MakeWorldAABBObject(DebugObjectType::WORLD_WIRE_AABB, bounds, transform, duration, startColor, endColor, mode));
}

void DebugGizmos::AddWorldCapsule(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldCapsuleObject(
			DebugObjectType::WORLD_CAPSULE,
			start,
			end,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldWireCapsule(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldCapsuleObject(
			DebugObjectType::WORLD_WIRE_CAPSULE,
			start,
			end,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddWorldArrow(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldArrowObject(DebugObjectType::WORLD_ARROW, start, end, radius, duration, startColor, endColor, mode));
}

void DebugGizmos::AddWorldWireArrow(
	RID             scenario,
	Vector3 const&  start,
	Vector3 const&  end,
	float           radius,
	float           duration,
	Color const&    startColor,
	Color const&    endColor,
	DebugRenderMode mode)
{
	AddDebugObject(
		scenario,
		MakeWorldArrowObject(
			DebugObjectType::WORLD_WIRE_ARROW,
			start,
			end,
			radius,
			duration,
			startColor,
			endColor,
			mode));
}

void DebugGizmos::AddBasis(
	RID              scenario,
	Matrix4x4 const& transform,
	float            duration,
	float            length,
	float            radius,
	float            colorScale,
	float            alphaScale,
	DebugRenderMode  mode)
{
	Color const kAxisXColor(1.f, 70.f / 255.f, 105.f / 255.f, 1.f);
	Color const kAxisYColor(155.f / 255.f, 225.f / 255.f, 20.f / 255.f, 1.f);
	Color const kAxisZColor(55.f / 255.f, 160.f / 255.f, 1.f, 1.f);

	Vector3 origin = transform.GetTranslation3D();
	Vector3 xEnd   = transform.TransformPosition3D(Vector3(length, 0.f, 0.f));
	Vector3 yEnd   = transform.TransformPosition3D(Vector3(0.f, length, 0.f));
	Vector3 zEnd   = transform.TransformPosition3D(Vector3(0.f, 0.f, length));

	Color xColor = Interpolate(Color::Black, kAxisXColor, colorScale);
	Color yColor = Interpolate(Color::Black, kAxisYColor, colorScale);
	Color zColor = Interpolate(Color::Black, kAxisZColor, colorScale);

	xColor.a = xColor.a * alphaScale;
	yColor.a = yColor.a * alphaScale;
	zColor.a = zColor.a * alphaScale;

	AddWorldArrow(scenario, origin, xEnd, radius, duration, xColor, xColor, mode);
	AddWorldArrow(scenario, origin, yEnd, radius, duration, yColor, yColor, mode);
	AddWorldArrow(scenario, origin, zEnd, radius, duration, zColor, zColor, mode);
}

void DebugGizmos::AddWorldBasis(RID scenario, Matrix4x4 const& transform, float duration, DebugRenderMode mode)
{
	AddBasis(scenario, transform, duration, 1.0f, 0.1f, 1.0f, 1.0f, mode);
}

void DebugGizmos::AddWorldText(
	RID                scenario,
	std::string const& text,
	Matrix4x4 const&   transform,
	float              textHeight,
	Vector2 const&     alignment,
	float              duration,
	Color const&       startColor,
	Color const&       endColor,
	DebugRenderMode    mode)
{
	DebugObject object = MakeDebugObject(DebugObjectType::WORLD_TEXT, duration, startColor, endColor, mode);
	object.text        = text;
	object.transform   = transform;
	object.textHeight  = textHeight;
	object.alignment   = alignment;
	AddDebugObject(scenario, std::move(object));
}

// — Geometry (screen space) —
void DebugGizmos::AddScreenText(
	RID                viewport,
	std::string const& text,
	AABB2 const&       box,
	float              cellHeight,
	Vector2 const&     alignment,
	float              duration,
	Color const&       startColor,
	Color const&       endColor)
{
	DebugObject object =
		MakeDebugObject(DebugObjectType::SCREEN_TEXT, duration, startColor, endColor, DebugRenderMode::ALWAYS);
	object.text       = text;
	object.screenBox  = box;
	object.textHeight = cellHeight;
	object.alignment  = alignment;
	AddDebugObject(viewport, std::move(object));
}

void DebugGizmos::AddMessage(
	RID viewport, std::string const& text, float duration, Color const& startColor, Color const& endColor)
{
	DebugObject object =
		MakeDebugObject(DebugObjectType::MESSAGE, duration, startColor, endColor, DebugRenderMode::ALWAYS);
	object.text       = text;
	object.textHeight = 24.f;
	object.alignment  = Vector2(0.f, 0.5f);
	AddDebugObject(viewport, std::move(object));
}

void DebugGizmos::AddWorldGrid(RID scenario, float duration, int halfExtent)
{
	Color const kAxisXColor(1.f, 70.f / 255.f, 105.f / 255.f, 1.f);
	Color const kAxisYColor(155.f / 255.f, 225.f / 255.f, 20.f / 255.f, 1.f);

	// Configurable parameters for grid generation.
	const float kLineHeight = 0.01f;

	// Thickness: only Base + Axis (Major treated same as Base)
	const float kBaseThickness = 0.002f;
	const float kAxisThickness = 0.01f;

	// Brightness: only Base + Axis (Major treated same as Base)
	const float kBaseBrightness = 0.25f;
	const float kAxisBrightness = 1.f;

	// Fade settings (hard-coded)
	const float kFadeStart = 10.f;
	const float kFadeEnd   = 30.f;

	// Segment size (hard-coded): smaller => smoother fade, more verts
	const float kSegmentLength = 1.f;

	int const clampedHalfExtent = halfExtent < 0 ? 0 : halfExtent;

	DebugObject object =
		MakeDebugObject(DebugObjectType::WORLD_GRID, duration, Color::White, Color::White, DebugRenderMode::USE_DEPTH);
	object.verts.clear();
	object.verts.reserve((clampedHalfExtent * 2 + 1) * 2 * 36);

	auto ComputeAlphaForDistance = [&](float d) -> float
	{
		float a = RangeMapClamped(d, kFadeStart, kFadeEnd, 1.f, 0.f);
		return a;
	};

	auto AddSegmentAABB = [&object, &ComputeAlphaForDistance](AABB3 const& aabb, Color baseColor)
	{
		// Use segment center distance to compute alpha
		Vector3 center = aabb.GetCenter();
		float   dist   = sqrtf(center.x * center.x + center.y * center.y);
		baseColor.a    = ComputeAlphaForDistance(dist);
		AddVertsForAABB3D(object.verts, aabb, baseColor);
	};

	for (int lineIndex = -clampedHalfExtent; lineIndex <= clampedHalfExtent; ++lineIndex)
	{
		bool const isAxis = (lineIndex == 0);

		float lineThickness = kBaseThickness;
		float brightness    = kBaseBrightness;

		if (isAxis)
		{
			lineThickness = kAxisThickness;
			brightness    = kAxisBrightness;
		}

		float const lineOffset    = static_cast<float>(lineIndex);
		float const halfThickness = lineThickness * 0.5f;

		Color xParallelColor = kAxisXColor * brightness;
		Color yParallelColor = kAxisYColor * brightness;

		if (!isAxis)
		{
			xParallelColor = Color::Gray;
			yParallelColor = Color::Gray;
		}

		// Split each long strip into small segments along its length.
		float const minCoord = -static_cast<float>(clampedHalfExtent);
		float const maxCoord = static_cast<float>(clampedHalfExtent);

		// X-axis parallel lines (vary Y, span X)
		for (float x = minCoord; x < maxCoord; x += kSegmentLength)
		{
			float x0 = x;
			float x1 = x + kSegmentLength;
			if (x1 > maxCoord)
			{
				x1 = maxCoord;
			}

			AddSegmentAABB(
				AABB3(
					Vector3(x0, lineOffset - halfThickness, 0.f),
					Vector3(x1, lineOffset + halfThickness, kLineHeight)),
				xParallelColor);
		}

		// Y-axis parallel lines (vary X, span Y)
		for (float y = minCoord; y < maxCoord; y += kSegmentLength)
		{
			float y0 = y;
			float y1 = y + kSegmentLength;
			if (y1 > maxCoord)
			{
				y1 = maxCoord;
			}

			AddSegmentAABB(
				AABB3(
					Vector3(lineOffset - halfThickness, y0, 0.f),
					Vector3(lineOffset + halfThickness, y1, kLineHeight)),
				yParallelColor);
		}
	}

	AddDebugObject(scenario, std::move(object));
}
