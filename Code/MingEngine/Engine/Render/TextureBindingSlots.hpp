#pragma once

namespace SurfaceSamplerSlot
{
static const unsigned int PointClamp    = 12;
static const unsigned int BilinearClamp = 13;
static const unsigned int PointWrap     = 14;
static const unsigned int BilinearWrap  = 15;
} // namespace SurfaceSamplerSlot

namespace SurfaceTextureSlot
{
static const unsigned int Diffuse = 0;
static const unsigned int Normal  = 1;
static const unsigned int SGE     = 2;
static const unsigned int Count   = 3;
} // namespace SurfaceTextureSlot

namespace RenderPassTextureSlot
{
static const unsigned int MainLightShadow = 16;
static const unsigned int Count = 17;
}

namespace PostProcessTextureSlot
{
static const unsigned int Color            = 0;
static const unsigned int Depth            = 1;
static const unsigned int Normal           = 2;
static const unsigned int CustomInputStart = 8;
static const unsigned int MaxSamplerSlots  = 16;
} // namespace PostProcessTextureSlot
