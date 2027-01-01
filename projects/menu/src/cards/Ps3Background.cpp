// The PlayStation 3's wave on the console's GPU: see Ps3Background.hpp. The
// passes and their order are the original's (spline.js, postprocess.js in
// Ps3Wave.hpp): the backdrop into 64 x 32, the cloth's light into a buffer of its
// own, both exposed into a picture, the glare drawn out of it, and all of it into
// the menu. One time a frame, however many times it is asked for.
#include "cards/Ps3Background.hpp"
#include "cards/Ps3Wave.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace cards::ps3bg {
namespace {

using nxui::GpuDevice;
using nxui::GpuPool;

constexpr int M = ps3::Wave::kMesh, kLevels = 6;
constexpr std::uint32_t kW = 1280, kH = 720;
constexpr std::uint32_t kIndices = (M - 1) * (M - 1) * 6, kFrameBytes = 64 * 1024;
constexpr std::uint32_t kSpots = 2048, kSpotBytes = kSpots * sizeof(ps3::Flakes::Spot); // seen at once, in a frame
constexpr float kChange = 1.5f; // seconds from one look to another
// The glare is kept from 0 to 1 and multiplied by this only when it is added up.
constexpr float kGlareGain = 8.f;

enum { Back, Light, Screen, Pre, Acc, Pyr, Across = Pyr + kLevels, Down = Across + kLevels, Targets = Down + kLevels };
enum { ToneFs, CopyFs, GaussFs, SumFs, ShowFs, BackFs, WaveFs, WaveVs, PassVs, FlakeVs, FlakeFs, Shaders };
constexpr const char* kNames[Shaders] = {"ps3_tone_fsh", "ps3_copy_fsh", "ps3_gauss_fsh", "ps3_sum_fsh", "ps3_show_fsh",
                                         "ps3_back_fsh", "ps3_wave_fsh", "ps3_wave_vsh", "ps3_pass_vsh", "ps3_flake_vsh", "ps3_flake_fsh"};

// The uniform blocks, as the shaders lay them out (std140).
struct WaveBlock { float control[ps3::Wave::kPoints * 4]; float look[4]; };
struct BackBlock { float day[2][10][4], night[2][10][4], clock[4], mode[4]; };
struct PostBlock { float colour[4][4]; float size[2], exposure, whiteSqrRcp, threshold, dither; std::uint32_t noiseCount; float opacity; };
struct BlurBlock { float weight[8][4], step[4]; };
static_assert(sizeof(WaveBlock) == 5792 && sizeof(BackBlock) == 672 && sizeof(PostBlock) == 96 && sizeof(BlurBlock) == 144);

struct Vertex { float x, y; };

struct Gpu {
    dk::UniqueMemBlock images;
    std::uint32_t imageBytes = 0;
    GpuPool data;
    dk::Image target[Targets];
    std::uint32_t wide[Targets], tall[Targets];
    dk::Shader shader[Shaders];
    std::uint32_t vtx = 0, idx = 0, imgDesc = 0, samDesc = 0, frame[GpuDevice::NUM_FB]{};
    std::uint32_t spots[GpuDevice::NUM_FB]{}, corners = 0;
    std::uint32_t used = 0;   // of this frame's part
    int slot = 0;
};

struct State {
    std::unique_ptr<Gpu> gpu;
    bool failed = false;
    ps3::Wave wave;
    ps3::Flakes flakes;
    bool withFlakes = true;
    std::uint32_t spots = 0, spotSlot = 0; // of the last picture: how many, and where
    int shape = ShapeAuto, colour = 0;
    bool any = false;               // something was drawn already
    bool held = false;              // it waits under the picture of the way back
    ps3::Params now, from;
    ps3::Backdrop back, backFrom;
    bool music = false, musicFrom = false;
    float change = 1.f;             // 0 to 1, from one look to the next
    float in = 1.f, rush = 0.f, swell = 0.f; // turning on (5.7)
    std::uint32_t noise = 0;
    float still = 0.f;              // seconds with the same picture (motion off)
    std::uint64_t serial = ~0ull;
    std::chrono::steady_clock::time_point last{};
    PostBlock post{};
};
State g;

std::uint32_t up(std::uint32_t v, std::uint32_t a) { return (v + a - 1) & ~(a - 1); }

bool loadShader(GpuDevice& dev, dk::Shader& out, const char* name) {
    const std::string path = nxui::Renderer::shaderBasePath() + name + ".dksh";
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        DebugLog::log("[ps3] no shader %s", path.c_str());
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    // Read aside first: the code's memory is not the CPU's to work in.
    std::vector<unsigned char> code(size > 0 ? static_cast<std::size_t>(size) : 0);
    const bool read = !code.empty() && std::fread(code.data(), 1, code.size(), f) == code.size();
    std::fclose(f);
    const std::uint32_t at = read ? dev.codePool().alloc(static_cast<std::uint32_t>(size), DK_SHADER_CODE_ALIGNMENT) : UINT32_MAX;
    if (at == UINT32_MAX) {
        DebugLog::log("[ps3] shader %s: %s", name, read ? "no room" : "not readable");
        return false;
    }
    std::memcpy(dev.codePool().cpuAddr(at), code.data(), code.size());
    dk::ShaderMaker{dev.codePool().block, at}.initialize(out);
    return true;
}

bool prepare(GpuDevice& dev) {
    auto made = std::make_unique<Gpu>();
    Gpu& u = *made;
    for (int i = 0; i < Shaders; ++i)
        if (!loadShader(dev, u.shader[i], kNames[i])) return false;

    // The targets, all in one block. The glare's are fixed point (4.1): in floating
    // point one texel that was not a number spread through its six blurs and half of
    // the screen went pink. Here every value there can be is between 0 and 1.
    dk::ImageLayout layout[Targets];
    std::uint32_t at[Targets], total = 0;
    for (int i = 0; i < Targets; ++i) {
        const int level = i >= Pyr ? (i - Pyr) % kLevels : 0;
        u.wide[i] = i == Back ? 64 : i == Light || i == Screen ? kW : i == Pre || i == Acc ? 128 : 128u >> level;
        u.tall[i] = i == Back ? 32 : i == Light || i == Screen ? kH : i == Pre ? 540 : i == Acc ? 64 : 64u >> level;
        dk::ImageLayoutMaker{dev.device()}
            .setFlags(DkImageFlags_UsageRender)
            .setFormat(i == Back ? DkImageFormat_RGBA16_Float : i == Light ? DkImageFormat_RG8_Unorm
                       : i == Screen ? DkImageFormat_RGBA8_Unorm : DkImageFormat_RGBA16_Unorm)
            .setDimensions(u.wide[i], u.tall[i])
            .initialize(layout[i]);
        at[i] = total = up(total, layout[i].getAlignment());
        total += static_cast<std::uint32_t>(layout[i].getSize());
    }
    u.images = dev.allocImageMemory(total); // counted with the menu's pictures
    if (!u.images) {
        DebugLog::log("[ps3] no memory for the targets (%u KB)", total / 1024);
        return false;
    }
    u.imageBytes = total;
    for (int i = 0; i < Targets; ++i) u.target[i].initialize(layout[i], u.images, at[i]);

    constexpr std::uint32_t vtxBytes = (M * M + 3) * sizeof(Vertex), idxBytes = kIndices * sizeof(std::uint16_t);
    const std::uint32_t bytes = up(vtxBytes, 256) + up(idxBytes, 256) + up(Targets * sizeof(DkImageDescriptor), 256) + 256 +
                                GpuDevice::NUM_FB * (kFrameBytes + kSpotBytes) + 2048;
    if (!u.data.create(dev.device(), bytes, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached)) {
        DebugLog::log("[ps3] no memory for the mesh (%u KB)", bytes / 1024);
        dev.freeImageMemory(total);
        return false;
    }
    u.vtx = u.data.alloc(vtxBytes, 256);
    u.idx = u.data.alloc(idxBytes, 256);
    u.imgDesc = u.data.alloc(Targets * sizeof(DkImageDescriptor), DK_IMAGE_DESCRIPTOR_ALIGNMENT);
    u.samDesc = u.data.alloc(sizeof(DkSamplerDescriptor), DK_SAMPLER_DESCRIPTOR_ALIGNMENT);
    for (auto& f : u.frame) f = u.data.alloc(kFrameBytes, DK_UNIFORM_BUF_ALIGNMENT);
    for (auto& s : u.spots) s = u.data.alloc(kSpotBytes, 256);
    u.corners = u.data.alloc(4 * sizeof(Vertex), 256);
    static constexpr Vertex kCorners[4] = {{-1.f, -1.f}, {1.f, -1.f}, {-1.f, 1.f}, {1.f, 1.f}};
    std::memcpy(u.data.cpuAddr(u.corners), kCorners, sizeof(kCorners));

    // The net's places, and after them the triangle that covers a whole target.
    std::vector<Vertex> net;
    net.reserve(M * M + 3);
    for (int y = 0; y < M; ++y)
        for (int x = 0; x < M; ++x) net.push_back({static_cast<float>(x), static_cast<float>(y)});
    net.insert(net.end(), {{-1.f, -1.f}, {3.f, -1.f}, {-1.f, 3.f}});
    std::memcpy(u.data.cpuAddr(u.vtx), net.data(), net.size() * sizeof(Vertex));
    std::vector<std::uint16_t> index;
    index.reserve(kIndices);
    for (int y = 0; y + 1 < M; ++y)
        for (int x = 0; x + 1 < M; ++x) {
            const auto a = static_cast<std::uint16_t>(M * y + x), b = static_cast<std::uint16_t>(a + M);
            for (const int i : {int(a), int(b), a + 1, int(b), a + 1, b + 1}) index.push_back(static_cast<std::uint16_t>(i));
        }
    std::memcpy(u.data.cpuAddr(u.idx), index.data(), index.size() * sizeof(std::uint16_t));

    auto* desc = static_cast<dk::ImageDescriptor*>(u.data.cpuAddr(u.imgDesc));
    for (int i = 0; i < Targets; ++i) {
        dk::ImageDescriptor d;
        d.initialize(dk::ImageView{u.target[i]});
        std::memcpy(static_cast<void*>(desc + i), &d, sizeof(d));
    }
    dk::SamplerDescriptor sampler;
    sampler.initialize(dk::Sampler{}.setFilter(DkFilter_Linear, DkFilter_Linear)
                           .setWrapMode(DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge));
    std::memcpy(u.data.cpuAddr(u.samDesc), &sampler, sizeof(sampler));
    DebugLog::log("[ps3] ready: %u KB of targets, %u KB of mesh", total / 1024, bytes / 1024);
    g.gpu = std::move(made);
    return true;
}

// One frame's recording.
struct Pass {
    Gpu& u;
    dk::CmdBuf cmd;

    template <class T>
    void block(DkStage stage, std::uint32_t binding, const T& v) {
        const std::uint32_t size = up(sizeof(T), DK_UNIFORM_BUF_ALIGNMENT);
        if (u.used + size > kFrameBytes) return; // never: a frame takes a fifth of it
        const std::uint32_t at = u.frame[u.slot] + u.used;
        u.used += size;
        std::memcpy(u.data.cpuAddr(at), &v, sizeof(T));
        cmd.bindUniformBuffer(stage, binding, u.data.gpuAddr(at), size);
    }
    void into(int t) {
        const dk::ImageView view{u.target[t]};
        cmd.bindRenderTargets(&view);
        cmd.setViewports(0, DkViewport{0.f, 0.f, float(u.wide[t]), float(u.tall[t]), 0.f, 1.f});
        cmd.setScissors(0, DkScissor{0, 0, u.wide[t], u.tall[t]});
    }
    // Emptied before it is drawn: nothing of what that memory held before, whatever a pass covers.
    void intoEmpty(int t) {
        into(t);
        cmd.clearColor(0, DkColorMask_RGBA, 0.f, 0.f, 0.f, 0.f);
    }
    void textures(std::initializer_list<int> list) {
        std::uint32_t n = 0;
        for (const int t : list) cmd.bindTextures(DkStage_Fragment, n++, dkMakeTextureHandle(static_cast<std::uint32_t>(t), 0));
    }
    void blend(bool on, DkBlendFactor src = DkBlendFactor_One, DkBlendFactor dst = DkBlendFactor_One) {
        cmd.bindColorState(dk::ColorState{}.setBlendEnable(0, on));
        if (on) cmd.bindBlendStates(0, dk::BlendState{}.setFactors(src, dst, src == DkBlendFactor_One ? src : DkBlendFactor_One, dst));
    }
    void program(int vs, int fs) { cmd.bindShaders(DkStageFlag_GraphicsMask, {&u.shader[vs], &u.shader[fs]}); }
    void cover() { cmd.draw(DkPrimitive_Triangles, 3, 1, M * M, 0); }
    // The flakes add their light to what is there.
    void flakes(std::uint32_t slot, std::uint32_t count, float alpha) {
        using Spot = ps3::Flakes::Spot;
        static const std::array<DkVtxAttribState, 5> attribs = {{
            DkVtxAttribState{0, 0, offsetof(Spot, at), DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0},
            DkVtxAttribState{0, 0, offsetof(Spot, across), DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0},
            DkVtxAttribState{0, 0, offsetof(Spot, up), DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0},
            DkVtxAttribState{0, 0, offsetof(Spot, colour), DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0},
            DkVtxAttribState{1, 0, 0, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0}}};
        static const std::array<DkVtxBufferState, 2> buffers = {{DkVtxBufferState{sizeof(Spot), 1}, DkVtxBufferState{sizeof(Vertex), 0}}};
        program(FlakeVs, FlakeFs);
        blend(true);
        const float opacity[4] = {alpha, 0.f, 0.f, 0.f};
        block(DkStage_Fragment, 1, opacity);
        cmd.bindVtxAttribState(attribs);
        cmd.bindVtxBufferState(buffers);
        cmd.bindVtxBuffer(0, u.data.gpuAddr(u.spots[slot]), kSpotBytes);
        cmd.bindVtxBuffer(1, u.data.gpuAddr(u.corners), 4 * sizeof(Vertex));
        cmd.draw(DkPrimitive_TriangleStrip, 4, count, 0, 0);
    }
    void done() { cmd.barrier(DkBarrier_Full, DkInvalidateFlags_Image); } // what was drawn can be read
    void begin() {
        cmd.bindImageDescriptorSet(u.data.gpuAddr(u.imgDesc), Targets);
        cmd.bindSamplerDescriptorSet(u.data.gpuAddr(u.samDesc), 1);
        cmd.barrier(DkBarrier_Full, DkInvalidateFlags_Descriptors);
        cmd.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));
        cmd.bindRasterizerState(dk::RasterizerState{}.setCullMode(DkFace_None));
        cmd.bindColorWriteState(dk::ColorWriteState{});
        static const std::array<DkVtxAttribState, 1> attribs = {{DkVtxAttribState{0, 0, 0, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0}}};
        cmd.bindVtxAttribState(attribs);
        cmd.bindVtxBufferState(DkVtxBufferState{sizeof(Vertex), 0});
        cmd.bindVtxBuffer(0, u.data.gpuAddr(u.vtx), (M * M + 3) * sizeof(Vertex));
    }
};

BackBlock backBlock(const ps3::Backdrop& b, bool music, float alpha) {
    BackBlock o;
    std::memcpy(o.day, b.day, sizeof(o.day));
    std::memcpy(o.night, b.night, sizeof(o.night));
    const float clock[4] = {b.dayTime, b.nightTime, b.monthTime, b.nightBrightness}, mode[4] = {b.nightDayBlend, music ? 1.f : 0.f, alpha, b.dayTime};
    std::memcpy(o.clock, clock, sizeof(clock));
    std::memcpy(o.mode, mode, sizeof(mode));
    return o;
}

// What the look asks for at this moment.
void lookNow(ps3::Params& p, ps3::Backdrop& back, bool& music) {
    const std::time_t t = std::time(nullptr);
    std::tm d{};
    localtime_r(&t, &d);
    float hour = float(d.tm_hour) + float(d.tm_min) / 60.f + float(d.tm_sec) / 3600.f;
    // One set for good is shown at its own hour, as it would be on the console.
    static constexpr struct { ps3::Set set; float hour; } kSets[ShapeCount] = {
        {ps3::Set::Base, 0.f}, {ps3::Set::Dawn, 6.f}, {ps3::Set::Day, 12.f}, {ps3::Set::Dusk, 18.f},
        {ps3::Set::Night, 0.f}, {ps3::Set::Music, 12.f}, {ps3::Set::Base, 10.f}};
    if (g.shape == ShapeAuto) {
        p = ps3::paramsAt(hour);
    } else {
        p = ps3::paramsOf(kSets[g.shape].set);
        hour = kSets[g.shape].hour;
    }
    music = g.shape == ShapeMusic;
    back = ps3::backdropAt(p, hour, g.colour > 0 ? g.colour - 1 : d.tm_mon, g.colour > 0 ? 1 : d.tm_mday, music);
}

float ease(float k) { k = std::clamp(k, 0.f, 1.f); return k * k * (3.f - 2.f * k); }

// The whole picture, into Screen and Acc.
void frame(nxui::Renderer& ren, float dt) {
    Gpu& u = *g.gpu;
    ps3::Params want;
    lookNow(want, g.back, g.music);
    g.change = std::min(1.f, g.change + dt / kChange);
    const float k = ease(g.change);
    g.now = k < 1.f ? ps3::blend(g.from, want, k) : want;
    const auto before = g.wave.control();
    g.now.brightness *= 1.f + 0.35f * g.rush;
    for (int i = 0, n = g.rush > 0.f && dt > 0.f ? 3 : 1; i < n; ++i) // in a rush it goes faster: three small steps
        g.wave.update(g.now, n == 1 ? dt : dt * (1.f + 4.f * g.rush) / 3.f, 16.f / 9.f);
    g.swell += dt;
    auto cloth = g.wave.control();
    ps3::arrive(cloth, g.in, g.rush, g.swell);
    g.spots = 0;
    if (g.withFlakes) {
        g.flakes.update(g.now, g.wave.control().data(), before.data(), dt, 16.f / 9.f);
        const auto& all = g.flakes.spots(g.now, 16.f / 9.f);
        g.spots = std::min<std::uint32_t>(static_cast<std::uint32_t>(all.size()), kSpots);
        g.spotSlot = static_cast<std::uint32_t>(u.slot);
        std::memcpy(u.data.cpuAddr(u.spots[u.slot]), all.data(), g.spots * sizeof(all[0]));
    }

    Pass p{u, ren.gpu().cmdBuf()};
    p.begin();
    // The backdrop; while it changes, the old one under the new one.
    p.intoEmpty(Back);
    p.program(PassVs, BackFs);
    p.blend(false);
    if (k < 1.f) {
        p.block(DkStage_Fragment, 1, backBlock(g.backFrom, g.musicFrom, 1.f));
        p.cover();
        p.blend(true, DkBlendFactor_SrcAlpha, DkBlendFactor_InvSrcAlpha);
    }
    p.block(DkStage_Fragment, 1, backBlock(g.back, g.music, k));
    p.cover();

    // The cloth adds its light, layer over layer.
    p.intoEmpty(Light);
    p.program(WaveVs, WaveFs);
    p.blend(true);
    WaveBlock wave{};
    std::memcpy(wave.control, cloth.data(), sizeof(wave.control));
    wave.look[0] = g.now.mipmapBias;
    wave.look[1] = g.now.brightness;
    wave.look[2] = g.now.fresnel;
    p.block(DkStage_Vertex, 0, wave);
    static const auto rim = ps3::fresnelTable();
    p.block(DkStage_Fragment, 1, rim);
    p.cmd.bindIdxBuffer(DkIdxFormat_Uint16, u.data.gpuAddr(u.idx));
    p.cmd.drawIndexed(DkPrimitive_Triangles, kIndices, 1, 0, 0, 0);
    p.done();

    // Exposed into a picture.
    PostBlock& post = g.post;
    for (int i = 0; i < 4; ++i)
        for (int c = 0; c < 3; ++c) post.colour[i][c] = g.now.colour[i][c];
    post.size[0] = float(kW);
    post.size[1] = float(kH);
    post.exposure = g.now.exposure;
    post.whiteSqrRcp = g.now.whiteLevel != 0.f ? 1.f / (g.now.whiteLevel * g.now.whiteLevel) : 0.f;
    post.threshold = g.now.glareThresh;
    post.dither = g.now.dither;
    post.noiseCount = g.noise;
    post.opacity = 1.f;
    g.noise += 1024;
    p.blend(false);
    p.intoEmpty(Screen);
    p.program(PassVs, ToneFs);
    p.textures({Back, Light});
    p.block(DkStage_Fragment, 1, post);
    p.cover();
    p.done();

    // Its glare: what is bright, halved five times, each size blurred, all added up.
    const std::array<float, 4> masked{1.f}, plain{};
    p.program(PassVs, CopyFs);
    p.intoEmpty(Pre);
    p.textures({Screen});
    p.block(DkStage_Fragment, 1, masked);
    p.cover();
    p.done();
    p.block(DkStage_Fragment, 1, plain);
    for (int l = 0; l < kLevels; ++l) {
        p.intoEmpty(Pyr + l);
        p.textures({l == 0 ? Pre : Pyr + l - 1});
        p.cover();
        p.done();
    }
    const ps3::Glare glare = ps3::glareOf(g.now);
    p.program(PassVs, GaussFs);
    for (int down = 0; down < 2; ++down) {
        for (int l = 0; l < kLevels; ++l) {
            BlurBlock blur{};
            std::memcpy(blur.weight, glare.gauss, sizeof(blur.weight));
            blur.step[down] = 1.f / float(down ? u.tall[Pyr + l] : u.wide[Pyr + l]);
            p.intoEmpty((down ? Down : Across) + l);
            p.textures({(down ? Across : Pyr) + l});
            p.block(DkStage_Fragment, 1, blur);
            p.cover();
        }
        p.done();
    }
    std::array<float, 8> levels{};
    std::transform(std::begin(glare.levels), std::end(glare.levels), levels.begin(), [](float v) { return v * kGlareGain; });
    p.intoEmpty(Acc);
    p.program(PassVs, SumFs);
    p.textures({Down, Down + 1, Down + 2, Down + 3, Down + 4, Down + 5});
    p.block(DkStage_Fragment, 1, levels);
    p.cover();
    p.done();
}

} // namespace

void setLook(int shape, int colour, bool flakes) {
    g.withFlakes = flakes;
    shape = std::clamp(shape, 0, int(ShapeCount) - 1);
    colour = std::clamp(colour, 0, kColours - 1);
    if (shape == g.shape && colour == g.colour)
        return;
    if (g.any) { // from what is seen now
        g.from = g.now;
        g.backFrom = g.back;
        g.musicFrom = g.music;
        g.change = 0.f;
    }
    g.shape = shape;
    g.colour = colour;
}

bool draw(nxui::Renderer& ren, float alpha, bool motion) {
    if (g.failed)
        return false;
    if (!g.gpu && !prepare(ren.gpu())) {
        g.failed = true;
        return false;
    }
    alpha = std::clamp(alpha * ren.opacity(), 0.f, 1.f);
    if (alpha <= 0.f)
        return true;
    ren.beginForeign();
    Gpu& u = *g.gpu;
    if (g.serial != ren.frameSerial()) {
        g.serial = ren.frameSerial();
        u.slot = ren.gpu().slot();
        u.used = 0;
        const auto now = std::chrono::steady_clock::now();
        const float gone = std::chrono::duration<float>(now - g.last).count(), 
                    // A frame that took long is not made up for: it was seen as the wave rushing (4.2).
                    dt = g.any && !g.held ? std::clamp(gone, 0.f, 1.f / 30.f) : 0.f;
        g.last = now;
        const bool moves = motion || g.change < 1.f;
        g.still = moves ? 0.f : g.still + gone;
        if (!g.any || moves || g.still > 60.f) { // without motion the same picture serves, a minute at a time
            frame(ren, moves ? dt : 0.f);
            g.still = 0.f;
        }
        g.any = true;
    }
    // Into the menu, whatever it is drawing on.
    ren.endForeign();
    ren.beginForeign();
    Pass p{u, ren.gpu().cmdBuf()};
    p.begin();
    p.blend(true, DkBlendFactor_SrcAlpha, DkBlendFactor_InvSrcAlpha);
    p.program(PassVs, ShowFs);
    p.textures({Screen, Acc});
    PostBlock post = g.post;
    post.opacity = alpha;
    p.block(DkStage_Fragment, 1, post);
    p.cover();
    if (g.withFlakes && g.spots > 0) p.flakes(g.spotSlot, g.spots, alpha * ease(g.in * 2.f - 1.f));
    ren.endForeign();
    return true;
}

namespace {
constexpr char kKept[8] = {'P', 'W', 'A', 'V', 'E', '0', '0', '1'};
}

void keep(const char* path) {
    if (!g.any) {
        std::remove(path);
        return;
    }
    std::vector<unsigned char> out(std::begin(kKept), std::end(kKept));
    g.wave.keep(out);
    g.flakes.keep(out);
    std::FILE* f = std::fopen(path, "wb");
    if (!f)
        return;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    if (std::fclose(f) != 0 || !ok)
        std::remove(path);
}

void resume(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f)
        return;
    std::vector<unsigned char> in(256 * 1024);
    in.resize(std::fread(in.data(), 1, in.size(), f));
    std::fclose(f);
    if (in.size() < sizeof(kKept) || std::memcmp(in.data(), kKept, sizeof(kKept)) != 0)
        return;
    const unsigned char *at = in.data() + sizeof(kKept), *end = in.data() + in.size();
    ps3::Wave wave;
    if (!wave.take(at, end))
        return;
    g.wave = wave;
    const bool flakes = g.flakes.take(at, end);
    DebugLog::log("[ps3] goes on from where it was (flakes %d)", flakes ? 1 : 0);
}

void hold(bool on) { g.held = on; }

void enter(float in, float rush) {
    g.in = std::clamp(in, 0.f, 1.f);
    g.rush = std::clamp(rush, 0.f, 1.f);
}

void release(GpuDevice& gpu) {
    if (!g.gpu)
        return;
    gpu.waitIdle();
    if (GpuDevice::resourcesPinned()) { // the GPU never answered: its memory stays, as the menu's pictures do
        (void)g.gpu.release();
    } else {
        gpu.freeImageMemory(g.gpu->imageBytes);
        g.gpu.reset();
    }
    g.any = false;
    g.serial = ~0ull;
}

} // namespace cards::ps3bg
