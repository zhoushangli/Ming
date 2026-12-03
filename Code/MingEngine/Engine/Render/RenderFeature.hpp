#pragma once

#include "MingEngine/Engine/Render/RenderPasses.hpp"

class RenderPipeline;

class RenderFeature
{
public:
	virtual ~RenderFeature() = default;

	virtual void RegisterPasses(RenderPipeline* pipeline, RenderFrameData const* frame) = 0;
};

class SceneRenderFeature : public RenderFeature
{
public:
	void RegisterPasses(RenderPipeline* pipeline, RenderFrameData const* frame) override;

private:
	MainLightShadowCastPass m_mainLightShadowCast;
	OpaquePass m_opaque;
	TransparentPass m_transparent;
	CopySceneColorPass m_copySceneColor;
};

class UIRenderFeature : public RenderFeature
{
public:
	void RegisterPasses(RenderPipeline* pipeline, RenderFrameData const* frame) override;

private:
	UIPass m_ui;
};
