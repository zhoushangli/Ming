#pragma once

#include <vector>

class RenderFeature;
class RenderPass;
class RenderGraph;
struct RenderFrameData;
class Projection;

class RenderPipeline
{
public:
    RenderPipeline();
    ~RenderPipeline();

    RenderPipeline(RenderPipeline const&) = delete;
    RenderPipeline& operator=(RenderPipeline const&) = delete;

    void AddFeature(RenderFeature* feature);
    void AddPass(RenderPass* pass);
    void Record(RenderGraph* graph, RenderFrameData const* frame, Projection const& projection);

private:
    std::vector<RenderFeature*> m_features;
    std::vector<RenderPass*> m_passes;
};
