#pragma once
// What an engine pass (NVFP4, INT8 or FP8) is handed as its motion: the rule only, so a host test can run it.
//
// The engine reads a texture of the motion's own size, starting at 0,0, in a format it takes (RG16F, RG32F or RGBA16F;
// engine_nvfp4/shim.cpp SupportedMotionFormat is the same list and must stay so). The game's motion often is not that:
// a rectangle of a bigger texture, the packed motion of Compress screen edges (allocated for the biggest picture, only
// a part used), or a format such as RG16 SNORM or RGBA32F. One step before the pass makes it fit (DlssNr_Dx12.cpp
// EngineMotionFor); nothing is copied when it already does.

#include <dxgiformat.h>

namespace DlssNr::EngineMotion
{
enum class Plan
{
    AsIs,    // the texture is the rectangle, in a format the engine reads
    Crop,    // a plain copy of the rectangle into a texture of its own (same format)
    Convert, // a shader copy of the rectangle into an RG32F texture of its own
    Refuse   // the rectangle does not fit the texture, or the format cannot be read as float
};

inline bool EngineReads(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_R16G16_FLOAT || f == DXGI_FORMAT_R32G32_FLOAT || f == DXGI_FORMAT_R16G16B16A16_FLOAT;
}

// The format the conversion writes: every float the game could have written fits, and a UAV store of it is universal
inline constexpr DXGI_FORMAT kConvertedFormat = DXGI_FORMAT_R32G32_FLOAT;

// Typed float / normalised formats with two to four channels. Typeless and integer formats are not read here: a
// typeless view needs a guess about what the game stored, an integer one is not a vector.
inline bool CanConvert(DXGI_FORMAT f)
{
    switch (f)
    {
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R16G16_UNORM:
    case DXGI_FORMAT_R16G16_SNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_SNORM:
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R8G8_SNORM:
    case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return true;
    default:
        return false;
    }
}

struct Decision
{
    Plan plan = Plan::Refuse;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // the texture the engine is handed (AsIs: the game's own)
};

// textureW/H and format: the texture holding the motion; baseX/Y and width/height: the rectangle of it that is the
// motion (the whole texture when the game made it so).
inline Decision Decide(unsigned textureW, unsigned textureH, DXGI_FORMAT format, unsigned baseX, unsigned baseY,
                       unsigned width, unsigned height)
{
    Decision d;
    if (width == 0 || height == 0 || textureW == 0 || textureH == 0 || baseX > textureW || baseY > textureH ||
        width > textureW - baseX || height > textureH - baseY)
        return d;

    const bool whole = baseX == 0 && baseY == 0 && width == textureW && height == textureH;
    if (EngineReads(format))
    {
        d.plan = whole ? Plan::AsIs : Plan::Crop;
        d.format = format;
    }
    else if (CanConvert(format))
    {
        d.plan = Plan::Convert;
        d.format = kConvertedFormat;
    }
    return d;
}
} // namespace DlssNr::EngineMotion
