#include "MingEngine/Engine/Render/Render3D/Render3DPasses.hpp"

#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

void SkyboxPass::Execute(RenderPassContext& context)
{
	ViewportData const* viewport = context.m_viewport;
	context.m_backend.BindRenderTargets(
		viewport->m_render3D.m_sceneColorTexture,
		viewport->m_render3D.m_sceneDepthTexture,
		RID::Invalid);

	for (RenderRequest const& request : viewport->m_renderRequests[(int)RenderRequestPass::Skybox])
	{
		context.m_server.ExecuteRenderRequest(request);
	}
}

void OpaquePass::Execute(RenderPassContext& context)
{
	ViewportData const* viewport = context.m_viewport;
	context.m_backend.BindRenderTargets(
		viewport->m_render3D.m_sceneColorTexture,
		viewport->m_render3D.m_sceneDepthTexture,
		viewport->m_render3D.m_sceneNormalTexture);

	// 1) Scene opaque objects write depth first
	for (RenderRequest const& request : viewport->m_renderRequests[(int)RenderRequestPass::Opaque])
	{
		context.m_server.ExecuteRenderRequest(request);
	}

	// 2) Gizmos world objects
	//    X-Ray objects use DepthMode::DISABLED / future GREATER to draw behind geometry.
	//    Normal objects use DepthMode::READ_WRITE_LESS_EQUAL to draw in front.
	for (RenderRequest const& request : DebugGizmos::GetRenderRequests(RenderRequestPass::Opaque))
	{
		context.m_server.ExecuteRenderRequest(request);
	}
}

