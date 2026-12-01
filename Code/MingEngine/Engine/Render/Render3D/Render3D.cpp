#include "MingEngine/Engine/Render/Render3D/Render3D.hpp"

#include "MingEngine/Core/Memory.hpp"
#include "MingEngine/Engine/Render/Render3D/Render3DPasses.hpp"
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

Render3D::Render3D(RenderServer& server, RenderBackend& backend) : m_server(server), m_backend(backend)
{
	m_passes.push_back(MemNew<SkyboxPass>());
	m_passes.push_back(MemNew<OpaquePass>());
}

Render3D::~Render3D()
{
	for (RenderPass* pass : m_passes)
	{
		MemDelete(pass);
	}
}

void Render3D::Render(ViewportData* viewport, CameraData const& camera)
{
	m_backend.SetViewport(viewport->m_outputResolution, viewport->m_outputRect.m_mins);
	Projection projection(camera, GetViewportAspect(viewport));
	m_backend.BindCamera(projection);

	RenderPassContext context{m_server, m_backend, viewport};
	for (RenderPass* pass : m_passes)
	{
		pass->Execute(context);
	}

	// RenderPostProcess(viewport, projection);
}

void Render3D::RenderOverlay(ViewportData const* viewport, CameraData const& camera)
{
	Projection projection(camera, GetViewportAspect(viewport));
	m_backend.BindRenderTarget(viewport->m_viewportOutputTexture);
	m_backend.BindCamera(projection);
	for (RenderRequest const& request : viewport->m_renderRequests[(int)RenderRequestPass::EditorOverlay])
	{
		m_server.ExecuteRenderRequest(request);
	}
}

// Post-processing is retained here for a later implementation pass.
// e.g. restore this function and allocate Ping/Pong before enabling the chain
// void Render3D::RenderPostProcess(ViewportData* viewport, Projection const& projection)
// {
// 	// Prepare post-process constants
// 	PostProcessConstants postProcessConstants;
// 	postProcessConstants.m_screenDimensions = (Vector2)viewport->m_outputResolution;
// 	postProcessConstants.m_cameraNear       = projection.GetNearZ();
// 	postProcessConstants.m_cameraFar        = projection.GetFarZ();
// 	m_backend.UpdateAndBindConstantBuffer(BuiltinConstantBufferType::PostProcess, postProcessConstants);
//
// 	PostProcessContext context;
// 	context.m_camera           = &projection;
// 	context.m_sceneColor       = viewport->m_render3D.m_sceneColorTexture;
// 	context.m_sceneDepth       = viewport->m_render3D.m_sceneDepthTexture;
// 	context.m_sceneNormal      = viewport->m_render3D.m_sceneNormalTexture;
// 	context.m_ping             = viewport->m_render3D.m_pingTexture;
// 	context.m_pong             = viewport->m_render3D.m_pongTexture;
// 	context.m_outputResolution = viewport->m_outputResolution;
//
// 	RID finalColor = viewport->m_render3D.m_postProcessChain.Render(m_backend, context);
//
// 	m_backend.BindRenderTarget(viewport->m_viewportOutputTexture);
// 	m_backend.BindPostProcessInputs(finalColor, viewport->m_render3D.m_sceneDepthTexture, viewport->m_render3D.m_sceneNormalTexture);
// 	RID copyShader = m_server.m_copyShader;
// 	m_backend.DrawFullscreenTriangle(copyShader, L"CopyPostProcessToOutput");
// 	m_backend.UnbindAllShaderResourceViews();
// }
