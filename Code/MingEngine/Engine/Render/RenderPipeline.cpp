#include "MingEngine/Engine/Render/RenderPipeline.hpp"

#include "MingEngine/Core/Memory.hpp"
#include "MingEngine/Engine/Render/RenderFeature.hpp"
#include "MingEngine/Engine/Render/RenderGraph.hpp"

RenderPipeline::RenderPipeline()
{
}

RenderPipeline::~RenderPipeline()
{
	for (RenderFeature* feature : m_features)
	{
		MemDelete(feature);
	}
}

void RenderPipeline::AddFeature(RenderFeature* feature)
{
	if (feature != nullptr)
	{
		m_features.push_back(feature);
	}
}

void RenderPipeline::AddPass(RenderPass* pass)
{
	if (pass != nullptr)
	{
		m_passes.push_back(pass);
	}
}

void RenderPipeline::Record(RenderGraph* graph, RenderFrameData const* frame, Projection const& projection)
{
	if (graph == nullptr || frame == nullptr)
	{
		return;
	}

	graph->SetProjection(projection);
	m_passes.clear();
	for (RenderFeature* feature : m_features)
	{
		feature->RegisterPasses(this, frame);
	}
	for (RenderPass* pass : m_passes)
	{
		pass->Record(graph, frame);
	}
	m_passes.clear();
}

void SceneRenderFeature::RegisterPasses(RenderPipeline* pipeline, RenderFrameData const* frame)
{
	if (pipeline == nullptr || frame == nullptr)
	{
		return;
	}

	pipeline->AddPass(&m_mainLightShadowCast);
	pipeline->AddPass(&m_opaque);
	pipeline->AddPass(&m_transparent);
	pipeline->AddPass(&m_copySceneColor);
}

void UIRenderFeature::RegisterPasses(RenderPipeline* pipeline, RenderFrameData const* frame)
{
	if (pipeline == nullptr || frame == nullptr)
	{
		return;
	}

	pipeline->AddPass(&m_ui);
}
