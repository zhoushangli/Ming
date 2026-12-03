#pragma once

#include "MingEngine/Engine/Render/RenderPass.hpp"

class MainLightShadowCastPass : public RenderPass
{
public:
	void Record(RenderGraph* graph, RenderFrameData const* frame) override;
};

class OpaquePass : public RenderPass
{
public:
	void Record(RenderGraph* graph, RenderFrameData const* frame) override;
};

class TransparentPass : public RenderPass
{
public:
	void Record(RenderGraph* graph, RenderFrameData const* frame) override;
};

class CopySceneColorPass : public RenderPass
{
public:
	void Record(RenderGraph* graph, RenderFrameData const* frame) override;
};

class UIPass : public RenderPass
{
public:
	void Record(RenderGraph* graph, RenderFrameData const* frame) override;
};
