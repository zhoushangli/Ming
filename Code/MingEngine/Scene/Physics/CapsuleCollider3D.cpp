#include "MingEngine/Scene/Physics/CapsuleCollider3D.hpp"

#include "MingEngine/Core/Render/Color.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"

CapsuleCollider3D::CapsuleCollider3D(Capsule3 const& capsule)
{
	m_localStart = capsule.m_start;
	m_localEnd   = capsule.m_end;
	m_radius     = capsule.m_radius;
}

void CapsuleCollider3D::RenderDebug() const
{
	if (GetViewport() == nullptr || g_engine->m_debugGizmos == nullptr)
	{
		return;
	}

	Vector3 worldStart = GetWorldTransform().TransformPosition3D(m_localStart);
	Vector3 worldEnd   = GetWorldTransform().TransformPosition3D(m_localEnd);

	g_engine->m_debugGizmos->AddWorldWireCapsule(GetViewport()->GetScenarioRID(), worldStart, worldEnd, m_radius, 0.f, Color::Orange, Color::Orange);
}
