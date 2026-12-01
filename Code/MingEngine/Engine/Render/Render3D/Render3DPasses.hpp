#pragma once

#include "MingEngine/Engine/Render/RenderPass.hpp"

class SkyboxPass : public RenderPass
{
public:
	void Execute(RenderPassContext& context) override;
};

class OpaquePass : public RenderPass
{
public:
	void Execute(RenderPassContext& context) override;
};
