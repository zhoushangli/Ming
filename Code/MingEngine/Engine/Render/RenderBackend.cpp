#include "MingEngine/Engine/Render/RenderBackend.hpp"

#include "MingEngine/Engine/Render/ConstantBuffer.hpp"
#include "MingEngine/Engine/Render/RenderContext.hpp"

bool RenderBackend::BindMaterial(
	MaterialData const& material,
	std::vector<MaterialTextureBinding> const& textureOverrides,
	RID defaultWhite, RID defaultNormal, RID defaultSGE)
{
	ShaderData* shader = ResolveShader(material.m_shader);
	if (shader == nullptr)
	{
		return false;
	}

	BindShader(shader);
	if (!material.m_parameterBytes.empty())
	{
		unsigned int size = static_cast<unsigned int>(material.m_parameterBytes.size());
		if (m_materialParameterBufferCapacity < size)
		{
			delete m_materialParameterBuffer;
			m_materialParameterBuffer = CreateConstantBuffer(size);
			m_materialParameterBufferCapacity = size;
		}
		CopyCPUToGPU(material.m_parameterBytes.data(), size, m_materialParameterBuffer);
		BindConstantBuffer(m_materialParameterBuffer, 6);
	}
	else
	{
		BindConstantBuffer(nullptr, 6);
	}

	// 1) Reset unused texture slots before applying this draw's bindings.
	UnbindAllShaderResourceViews();
	for (unsigned int slot = 0; slot < PostProcessTextureSlot::MaxSamplerSlots; ++slot)
	{
		BindSampler(SamplerMode::POINT_CLAMP, slot);
	}
	BindTexture(defaultWhite, SurfaceTextureSlot::Diffuse);
	BindTexture(defaultNormal, SurfaceTextureSlot::Normal);
	BindTexture(defaultSGE, SurfaceTextureSlot::SGE);
	auto bind = [&](MaterialTextureBinding const& binding)
	{
		if (binding.m_slot >= PostProcessTextureSlot::MaxSamplerSlots)
		{
			return;
		}
		RID fallback = binding.m_slot == SurfaceTextureSlot::Normal ? defaultNormal
			: binding.m_slot == SurfaceTextureSlot::SGE ? defaultSGE : defaultWhite;
		TextureData* texture = ResolveTexture(binding.m_texture);
		BindTexture(texture != nullptr ? texture : ResolveTexture(fallback), binding.m_slot);
		BindSampler(texture != nullptr ? binding.m_samplerMode : SamplerMode::POINT_CLAMP, binding.m_slot);
	};
	for (auto const& binding : material.m_textures)
	{
		bind(binding);
	}
	for (auto const& binding : textureOverrides)
	{
		bind(binding);
	}

	// 2) Restore fixed surface samplers after per-texture bindings.
	BindSampler(SamplerMode::POINT_CLAMP, SurfaceSamplerSlot::PointClamp);
	BindSampler(SamplerMode::BILINEAR_CLAMP, SurfaceSamplerSlot::BilinearClamp);
	BindSampler(SamplerMode::POINT_WRAP, SurfaceSamplerSlot::PointWrap);
	BindSampler(SamplerMode::BILINEAR_WRAP, SurfaceSamplerSlot::BilinearWrap);

	return true;
}

void RenderBackend::ReleaseMaterialResources()
{
	delete m_materialParameterBuffer;
	m_materialParameterBuffer = nullptr;
	m_materialParameterBufferCapacity = 0;
}
