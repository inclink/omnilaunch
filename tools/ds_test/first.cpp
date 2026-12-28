// See view.sh. The first thing drawn after a fence brings its shaders, texture
// and place: with nothing drawn before the game, the GPU stopped (up to 4.3).
#include <cstdint>
#include <cstdio>
#include <vector>
using u32 = uint32_t;
struct DkScissor { u32 x, y, width, height; };
namespace dk { struct Fence {}; }
struct Texture { int ImageDescriptorIdx = -1; };
std::vector<Texture> Textures(4);
std::vector<u32> UsedTextures;
std::vector<DkScissor> ScissorStack{{0, 0, 1280, 720}};
u32 CurSampler = 0;
#include "draw.inc"
int main() {
    int bad = 0;
    dk::Fence f;
    for (u32 texture : {0u, 1u}) {
        DrawCalls.clear();
        WaitForFenceReady(f);
        IssueDrawCall(texture, 6); IssueDrawCall(texture, 6); // one call
        SignalFence(f);
        IssueDrawCall(texture, 6); IssueDrawCall(3, 6);       // two
        const u32 all = drawCallDirty_Shader | drawCallDirty_Texture | drawCallDirty_Sampler | drawCallDirty_Scissor;
        const u32 fences = drawCallDirty_WaitFence | drawCallDirty_SignalFence;
        bool ok = DrawCalls.size() == 5 && DrawCalls[1].Count == 12;
        for (size_t i : {1, 3}) ok = ok && (DrawCalls[i].Dirty & all) == all && !(DrawCalls[i].Dirty & fences);
        ok = ok && DrawCalls[4].Dirty == drawCallDirty_Texture;
        if (!ok) { ++bad; std::printf("first: texture %u drawn without all it needs\n", texture); }
    }
    std::printf(bad ? "first: %d failed\n" : "first: OK\n", bad);
    return bad != 0;
}
