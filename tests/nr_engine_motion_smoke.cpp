// x64 MSVC: cl /std:c++20 /EHsc /W4 /WX /O2 tests/nr_engine_motion_smoke.cpp
// What an engine pass is handed as motion (OptiScaler/shaders/dlssnr/DlssNr_EngineMotion.h): used as it is, cropped,
// converted, or refused, for the sub-rectangle, the packed (Compress screen edges) and the format cases.
#include "../OptiScaler/shaders/dlssnr/DlssNr_EngineMotion.h"

#include <cstdio>
#include <initializer_list>

using namespace DlssNr::EngineMotion;

static int g_fail = 0;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);                                                           \
            ++g_fail;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main()
{
    // Fits: nothing is copied, the format is the game's
    for (DXGI_FORMAT f : { DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT })
    {
        const Decision d = Decide(1920, 1080, f, 0, 0, 1920, 1080);
        CHECK(d.plan == Plan::AsIs);
        CHECK(d.format == f);
    }

    // A rectangle of a bigger texture: a plain copy, same format
    {
        const Decision d = Decide(3840, 2160, DXGI_FORMAT_R16G16_FLOAT, 96, 40, 1920, 1080);
        CHECK(d.plan == Plan::Crop && d.format == DXGI_FORMAT_R16G16_FLOAT);
    }

    // Packed motion (Compress screen edges): the texture is allocated for the biggest picture, a part from 0,0 is used
    {
        const Decision d = Decide(3840, 2160, DXGI_FORMAT_R32G32_FLOAT, 0, 0, 2560, 1440);
        CHECK(d.plan == Plan::Crop && d.format == DXGI_FORMAT_R32G32_FLOAT);
    }

    // Width right, height short (or the other way): still a crop
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 1920, 1000).plan == Plan::Crop);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 1800, 1080).plan == Plan::Crop);

    // A format the engine does not read: a shader copy into RG32F, whole or a rectangle
    for (DXGI_FORMAT f : { DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_UNORM,
                           DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R11G11B10_FLOAT })
    {
        const Decision whole = Decide(1920, 1080, f, 0, 0, 1920, 1080);
        CHECK(whole.plan == Plan::Convert && whole.format == DXGI_FORMAT_R32G32_FLOAT);
        const Decision part = Decide(3840, 2160, f, 10, 20, 1920, 1080);
        CHECK(part.plan == Plan::Convert && part.format == DXGI_FORMAT_R32G32_FLOAT);
    }
    CHECK(EngineReads(kConvertedFormat));

    // Not readable as a vector of floats
    for (DXGI_FORMAT f : { DXGI_FORMAT_R16G16_TYPELESS, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R16G16_UINT,
                           DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT })
        CHECK(Decide(1920, 1080, f, 0, 0, 1920, 1080).plan == Plan::Refuse);

    // A rectangle that is empty or leaves the texture is never copied
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 0, 1080).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 1920, 0).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 1, 0, 1920, 1080).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 1, 1920, 1080).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 2000, 1080).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 4000000000u, 0, 100, 100).plan == Plan::Refuse);
    CHECK(Decide(1920, 1080, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 4000000000u, 100).plan == Plan::Refuse);
    CHECK(Decide(0, 0, DXGI_FORMAT_R16G16_FLOAT, 0, 0, 0, 0).plan == Plan::Refuse);
    CHECK(Decide(3840, 2160, DXGI_FORMAT_R32G32B32A32_FLOAT, 3000, 0, 1920, 1080).plan == Plan::Refuse);

    if (g_fail == 0)
        std::printf("PASS\n");
    return g_fail == 0 ? 0 : 1;
}
