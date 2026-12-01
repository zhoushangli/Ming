#include "MingEngine/Engine/Render/Render2D/Render2D.hpp"

#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Render/Projection.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

namespace
{
float GetViewportAspect(ViewportData const* viewport)
{
	if (viewport == nullptr || viewport->m_outputResolution.y <= 0)
	{
		return 1.f;
	}

	return (float)viewport->m_outputResolution.x / (float)viewport->m_outputResolution.y;
}
}

Render2D::Render2D(RenderServer& server, RenderBackend& backend) : m_server(server), m_backend(backend)
{
}

void Render2D::Render(ViewportData const* viewport)
{
	m_backend.SetViewport(viewport->m_outputResolution, viewport->m_outputRect.m_mins);

	// UI uses a top-left origin with Y down, and one unit is one output pixel.
	// e.g. (0,0) is the top-left and (1920,1080) is the bottom-right
	CameraData uiCameraData;
	uiCameraData.m_mode  = CameraMode::Orthographic;
	uiCameraData.m_size  = (float)viewport->m_outputResolution.y;
	uiCameraData.m_nearZ = 0.f;
	uiCameraData.m_farZ  = 1.f;

	Projection uiProjection(uiCameraData, GetViewportAspect(viewport), true);
	m_backend.BindCamera(uiProjection);

	m_backend.BindRenderTarget(viewport->m_viewportOutputTexture);

	// 3) Gizmos screen text / messages
	if (viewport->m_presentToScreen || viewport->m_render3D.m_camera.IsValid())
	{
		for (RenderRequest const& request : DebugGizmos::GetRenderRequests(RenderRequestPass::UI))
		{
			m_server.ExecuteRenderRequest(request);
		}
	}

	std::vector<RenderRequest> const& uiRequests = viewport->m_renderRequests[(int)RenderRequestPass::UI];
	for (size_t requestIndex = 0; requestIndex < uiRequests.size(); ++requestIndex)
	{
		m_server.ExecuteRenderRequest(uiRequests[requestIndex]);
	}
}
