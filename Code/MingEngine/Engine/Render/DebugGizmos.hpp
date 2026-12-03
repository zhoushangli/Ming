#pragma once

#include "MingEngine/Core/Math/AABB3.hpp"
#include "MingEngine/Core/Math/CylinderZ3.hpp"
#include "MingEngine/Engine/Render/DebugObject.hpp"
#include "MingEngine/Scene/Resource/FontResource.hpp"

#include <map>

class RenderServer;

class DebugGizmos
{
public:
	DebugGizmos() = default;
	~DebugGizmos();

	DebugGizmos(DebugGizmos const&) = delete;
	DebugGizmos& operator=(DebugGizmos const&) = delete;

	void Startup(RenderServer& server);
	void Shutdown();
	void PrepareRenderData();
	void EndFrame(float deltaSeconds);

	void SetVisible();
	void SetHidden();
	void Clear();
	void ClearScenario(RID scenario);
	void ClearViewport(RID viewport);

	void AddWorldSphere(RID scenario,
		Vector3 const&  center,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireSphere(RID scenario,
		Vector3 const&  center,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldCylinder(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireCylinder(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireCylinder(RID scenario,
		CylinderZ3 const& cylinder,
		Color const&      color,
		float             duration,
		DebugRenderMode   mode = DebugRenderMode::USE_DEPTH);

	void AddWorldAABB(RID scenario,
		AABB3 const&    bounds,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldAABB(RID scenario,
		AABB3 const&     bounds,
		Matrix4x4 const& transform,
		float            duration,
		Color const&     startColor = Color::White,
		Color const&     endColor   = Color::White,
		DebugRenderMode  mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireAABB(RID scenario,
		AABB3 const&    bounds,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireAABB(RID scenario,
		AABB3 const&     bounds,
		Matrix4x4 const& transform,
		float            duration,
		Color const&     startColor = Color::White,
		Color const&     endColor   = Color::White,
		DebugRenderMode  mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldCapsule(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireCapsule(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldArrow(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldWireArrow(RID scenario,
		Vector3 const&  start,
		Vector3 const&  end,
		float           radius,
		float           duration,
		Color const&    startColor = Color::White,
		Color const&    endColor   = Color::White,
		DebugRenderMode mode       = DebugRenderMode::USE_DEPTH);

	void AddBasis(RID scenario,
		Matrix4x4 const& transform,
		float            duration,
		float            length,
		float            radius,
		float            colorScale = 1.0f,
		float            alphaScale = 1.0f,
		DebugRenderMode  mode       = DebugRenderMode::USE_DEPTH);

	void AddWorldBasis(RID scenario,
		Matrix4x4 const& transform, float duration, DebugRenderMode mode = DebugRenderMode::USE_DEPTH);

	void AddWorldText(RID scenario,
		std::string const& text,
		Matrix4x4 const&   transform,
		float              textHeight,
		Vector2 const&     alignment,
		float              duration,
		Color const&       startColor = Color::White,
		Color const&       endColor   = Color::White,
		DebugRenderMode    mode       = DebugRenderMode::USE_DEPTH);

	void AddScreenText(RID viewport,
		std::string const& text,
		AABB2 const&       box,
		float              cellHeight,
		Vector2 const&     alignment,
		float              duration,
		Color const&       startColor = Color::White,
		Color const&       endColor   = Color::White);

	void AddMessage(RID viewport,
		std::string const& text,
		float              duration   = 0.f,
		Color const&       startColor = Color::White,
		Color const&       endColor   = Color::White);

	void AddWorldGrid(RID scenario, float duration = -1.f, int halfExtent = 50);

private:
	void AddDebugObject(RID target, DebugObject&& object);
	void SetVisibility(bool visible);

private:
	RenderServer* m_renderServer = nullptr;
	bool m_isVisible = true;
	Ref<FontResource> m_font;
	std::vector<DebugObject> m_debugObjects;
	std::map<RID, RID> m_canvasLayers;
};
