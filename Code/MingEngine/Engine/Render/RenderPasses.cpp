#include "MingEngine/Engine/Render/RenderPasses.hpp"

#include "MingEngine/Engine/Render/RenderGraph.hpp"

void MainLightShadowCastPass::Record(RenderGraph* graph, RenderFrameData const* frame)
{
	if (graph == nullptr || frame == nullptr || frame->m_renderRequests == nullptr || !frame->m_hasMainLight
		|| !frame->m_mainLightShadowMap.IsValid() || !frame->m_shadowCastShader.IsValid())
	{
		return;
	}

	auto& pass = graph->AddRasterPass("MainLightShadowCast");
	pass.SetProjection(frame->m_mainLightProjection);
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
	if (frame->m_hasMainLight && frame->m_mainLightShadowMap.IsValid() && frame->m_shadowCastShader.IsValid())
	{
		pass.SetTextureInput(RenderPassTextureSlot::MainLightShadow, frame->m_mainLightShadowMap);
	}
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
	if (frame->m_hasMainLight && frame->m_mainLightShadowMap.IsValid() && frame->m_shadowCastShader.IsValid())
	{
		pass.SetTextureInput(RenderPassTextureSlot::MainLightShadow, frame->m_mainLightShadowMap);
	}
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
