#include "MingEngine/Engine/Render/RenderPasses.hpp"

#include "MingEngine/Engine/Render/RenderGraph.hpp"

void MainLightShadowCastPass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr || frame->m_renderRequests == nullptr || !frame->m_hasMainLight
		|| !frame->m_mainLightShadowMap.IsValid() || !frame->m_shadowCastShader.IsValid())
	{
		return;
	}

	Matrix4x4 lightTransform = frame->m_mainLightTransform;
	lightTransform.SetTranslation3D(Vector3::Zero);
	
	CameraData virtualCamera;
	virtualCamera.m_mode = CameraMode::Orthographic;
	virtualCamera.m_cameraToWorld = lightTransform;
	virtualCamera.m_nearZ = 0.1f;
	virtualCamera.m_farZ = 100.f;
	virtualCamera.m_size = 20.f;

	Projection lightProjection(virtualCamera, 1.f);

	auto& pass = graph->AddRasterPass("MainLightShadowCast");
	pass.SetProjection(lightProjection);
	pass.SetDepthAttachment(frame->m_mainLightShadowMap, true);
	pass.DrawRequests(
		(*frame->m_renderRequests)[static_cast<size_t>(RenderRequestPass::Opaque)],
		frame->m_shadowCastShader);
}

void OpaquePass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr || frame->m_renderRequests == nullptr)
	{
		return;
	}

	auto& pass = graph->AddRasterPass("Opaque");
	pass.SetColorAttachment(0, frame->m_sceneColor);
	pass.SetColorAttachment(1, frame->m_sceneNormal);
	pass.SetDepthAttachment(frame->m_sceneDepth);
	pass.DrawRequests((*frame->m_renderRequests)[static_cast<size_t>(RenderRequestPass::Opaque)]);
}

void TransparentPass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr || frame->m_renderRequests == nullptr)
	{
		return;
	}

	auto& pass = graph->AddRasterPass("Transparent");
	pass.SetColorAttachment(0, frame->m_sceneColor);
	pass.SetDepthAttachment(frame->m_sceneDepth);
	pass.DrawRequests((*frame->m_renderRequests)[static_cast<size_t>(RenderRequestPass::Transparent)]);
}

void CopySceneColorPass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr)
	{
		return;
	}

	auto& pass = graph->AddFullscreenPass("CopySceneColor");
	pass.SetColorAttachment(0, frame->m_output);
	pass.DrawFullscreen(
		frame->m_copyShader,
		{
			{ PostProcessTextureSlot::Color, frame->m_sceneColor },
			{ PostProcessTextureSlot::Depth, frame->m_defaultWhite },
			{ PostProcessTextureSlot::Normal, frame->m_defaultNormal },
		});
}

void UIPass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr || frame->m_renderRequests == nullptr)
	{
		return;
	}

	auto& pass = graph->AddRasterPass("UI");
	pass.SetColorAttachment(0, frame->m_output);
	pass.DrawRequests((*frame->m_renderRequests)[static_cast<size_t>(RenderRequestPass::UI)]);
}
