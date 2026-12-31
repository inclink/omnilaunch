// What stubs/deko3d.hpp promises, with OpenGL 4.5 (Mesa's, in software), and the
// parts of Gfx the renderers use.
#include <epoxy/gl.h>
#include <epoxy/egl.h>
#include "frontend/switch/Gfx.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
static std::map<DkGpuAddr, FakeBlock*> g_blocks; static u64 g_next = 1;
static FakeBlock* blockOf(DkGpuAddr a) { auto it = g_blocks.find(a >> 32 << 32); CHECK(it != g_blocks.end()); return it->second; }
static u32 offsetOf(DkGpuAddr a) { return (u32)a; }
static void ok(const char* w) { if (GLenum e = glGetError()) { printf("FAIL GL %x at %s\n", e, w); exit(1); } }
struct Fmt { GLenum internal, format, type; u32 bytes; };
static Fmt fmt(DkImageFormat f) { switch (f) {
    case DkImageFormat_R8_Uint: return {GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1}; case DkImageFormat_R16_Uint: return {GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, 2};
    case DkImageFormat_R32_Uint: return {GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 4}; case DkImageFormat_RGBA16_Uint: return {GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, 8};
    case DkImageFormat_RGBA8_Uint: return {GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, 4}; case DkImageFormat_RGBA8_Unorm: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4};
    default: return {GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, 2}; } }
static GLenum target(DkImageType t) { return t == DkImageType_2D ? GL_TEXTURE_2D : t == DkImageType_2DArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_BUFFER; }
namespace dk
{
UniqueMemBlock MemBlockMaker::create()
{
    CHECK(size % 0x1000 == 0);
    auto* b = new FakeBlock; b->size = size; b->base = g_next++ << 32; g_blocks[b->base] = b;
    glCreateBuffers(1, &b->buffer);
    const GLbitfield f = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    glNamedBufferStorage(b->buffer, size, nullptr, f | GL_DYNAMIC_STORAGE_BIT); ok("block");
    b->cpu = (u8*)glMapNamedBufferRange(b->buffer, 0, size, f); CHECK(b->cpu);
    memset(b->cpu, 0xCD, size); // the console's memory is not clean either
    MemBlock m; m.b = b; return UniqueMemBlock(m);
}
void UniqueMemBlock::free() { if (b) { glUnmapNamedBuffer(b->buffer); glDeleteBuffers(1, &b->buffer); g_blocks.erase(b->base); delete b; b = nullptr; } }
u32 ImageLayout::getSize() const { return (w * h * d * fmt(format).bytes + 511) & ~511u; }
void Image::initialize(const ImageLayout& layout, MemBlock m, u32 offset)
{
    CHECK(offset + layout.getSize() <= m.b->size && offset % 512 == 0);
    l = layout; const Fmt f = fmt(l.format);
    glCreateTextures(target(l.type), 1, &texture);
    if (l.type == DkImageType_Buffer) glTextureBufferRange(texture, f.internal, m.b->buffer, offset, l.w * f.bytes);
    else if (l.type == DkImageType_2D) glTextureStorage2D(texture, 1, f.internal, l.w, l.h);
    else glTextureStorage3D(texture, 1, f.internal, l.w, l.h, l.d);
    ok("image");
}
void ImageDescriptor::initialize(ImageView v, bool, bool) { *this = {}; texture = v.i->texture; target = ::target(v.i->l.type); format = fmt(v.i->l.format).internal; }
void SamplerDescriptor::initialize(const Sampler& s)
{
    auto w = [](DkWrapMode m) { return m == DkWrapMode_Repeat ? GL_REPEAT : m == DkWrapMode_MirroredRepeat ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE; };
    glCreateSamplers(1, &sampler); glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, w(s.u)); glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, w(s.v));
}
static DkGpuAddr g_images, g_samplers, g_vertices; static GLuint g_fbo, g_vao, g_pipe; static u32 g_stride, g_targets;
void CmdBuf::barrier(DkBarrier, u32) { glMemoryBarrier(GL_ALL_BARRIER_BITS); }
void CmdBuf::bindDepthStencilState(const DepthStencilState& s) { s.test ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST); glDepthMask(s.write); glDepthFunc(GL_NEVER + s.op - 1); }
void CmdBuf::bindImageDescriptorSet(DkGpuAddr a, u32) { g_images = a; } void CmdBuf::bindSamplerDescriptorSet(DkGpuAddr a, u32) { g_samplers = a; }
void CmdBuf::bindImages(DkStage, u32 first, List<DkResHandle> h) { for (auto x : h) { auto* d = (DkImageDescriptor*)(blockOf(g_images)->cpu + offsetOf(g_images)) + x; glBindImageTexture(first++, d->texture, 0, GL_FALSE, 0, GL_READ_WRITE, d->format); } ok("bindImages"); }
void CmdBuf::bindTextures(DkStage, u32 first, List<DkResHandle> h) { for (auto x : h) {
    auto* d = (DkImageDescriptor*)(blockOf(g_images)->cpu + offsetOf(g_images)) + (x & 0xFFFFF); auto* s = (DkSamplerDescriptor*)(blockOf(g_samplers)->cpu + offsetOf(g_samplers)) + (x >> 20);
    glBindTextureUnit(first, d->texture); glBindSampler(first++, d->target == GL_TEXTURE_BUFFER ? 0 : s->sampler); } ok("bindTextures"); }
void CmdBuf::bindRenderTargets(List<const ImageView*> c, const ImageView* d)
{
    if (!g_fbo) glGenFramebuffers(1, &g_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    GLenum bufs[2] = {GL_NONE, GL_NONE}; int i = 0;
    for (auto* v : c) { glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, v->i->texture, 0); bufs[i] = GL_COLOR_ATTACHMENT0 + i; i++; }
    for (g_targets = i; i < 2; i++) glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, 0, 0);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, d ? d->i->texture : 0, 0); glDrawBuffers(2, bufs); ok("targets");
}
void CmdBuf::bindShaders(u32 mask, List<const Shader*> list)
{
    if (mask == DkStageFlag_Compute) { glUseProgram((*list.begin())->program); return; }
    if (!g_pipe) glGenProgramPipelines(1, &g_pipe);
    glUseProgram(0); glBindProgramPipeline(g_pipe);
    for (auto* s : list) glUseProgramStages(g_pipe, s->stage == GL_VERTEX_SHADER ? GL_VERTEX_SHADER_BIT : GL_FRAGMENT_SHADER_BIT, s->program); ok("shaders");
}
void CmdBuf::bindStorageBuffers(DkStage, u32 first, List<DkBufExtents> l) { for (auto& e : l) glBindBufferRange(GL_SHADER_STORAGE_BUFFER, first++, blockOf(e.addr)->buffer, offsetOf(e.addr), e.size); ok("storage"); }
void CmdBuf::bindUniformBuffer(DkStage, u32 id, DkGpuAddr a, u32 size) { glBindBufferRange(GL_UNIFORM_BUFFER, id, blockOf(a)->buffer, offsetOf(a), size); ok("uniform"); }
void CmdBuf::bindVtxAttribState(List<DkVtxAttribState> l)
{
    if (!g_vao) glGenVertexArrays(1, &g_vao); glBindVertexArray(g_vao); for (int i = 0; i < 4; i++) glDisableVertexAttribArray(i);
    int i = 0; for (auto& a : l) { const int n = a.size == DkVtxAttribSize_4x16 ? 4 : a.size == DkVtxAttribSize_3x32 ? 3 : 1;
        if (a.type == DkVtxAttribType_Float) glVertexAttribFormat(i, n, GL_FLOAT, GL_FALSE, a.offset); else glVertexAttribIFormat(i, n, a.size == DkVtxAttribSize_4x16 ? GL_SHORT : GL_UNSIGNED_INT, a.offset);
        glVertexAttribBinding(i, 0); glEnableVertexAttribArray(i++); } ok("attribs");
}
void CmdBuf::bindVtxBuffer(u32, DkGpuAddr a, u32) { g_vertices = a; if (g_stride) glBindVertexBuffer(0, blockOf(a)->buffer, offsetOf(a), g_stride); }
void CmdBuf::bindVtxBufferState(List<DkVtxBufferState> l) { g_stride = l.begin()->stride; glVertexBindingDivisor(0, l.begin()->divisor); if (g_vertices) glBindVertexBuffer(0, blockOf(g_vertices)->buffer, offsetOf(g_vertices), g_stride); }
void CmdBuf::zero() { const GLuint z[4] = {}; for (u32 i = 0; i < g_targets; i++) glClearBufferuiv(GL_COLOR, i, z); glGetError(); }
void CmdBuf::clearDepthStencil(bool, float d, u8, u8) { glDepthMask(GL_TRUE); glClearBufferfv(GL_DEPTH, 0, &d); }
void CmdBuf::copyBuffer(DkGpuAddr s, DkGpuAddr d, u32 n) { CHECK(offsetOf(d) + n <= blockOf(d)->size); glMemoryBarrier(GL_ALL_BARRIER_BITS); glFinish(); memcpy(blockOf(d)->cpu + offsetOf(d), blockOf(s)->cpu + offsetOf(s), n); }
void CmdBuf::copyBufferToImage(DkCopyBuf s, ImageView v, DkImageRect r, u32)
{
    const Fmt f = fmt(v.i->l.format); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, blockOf(s.addr)->buffer); void* p = (void*)(size_t)offsetOf(s.addr);
    if (v.i->l.type == DkImageType_2D) glTextureSubImage2D(v.i->texture, 0, r.x, r.y, r.width, r.height, f.format, f.type, p); else glTextureSubImage3D(v.i->texture, 0, r.x, r.y, r.z, r.width, r.height, r.depth, f.format, f.type, p);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); ok("to image");
}
void CmdBuf::copyImageToBuffer(ImageView v, DkImageRect r, DkCopyBuf d, u32)
{
    const Fmt f = fmt(v.i->l.format); CHECK(r.width == v.i->l.w && r.height == v.i->l.h); // (the whole of it)
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glGetTextureImage(v.i->texture, 0, f.format, f.type, r.width * r.height * f.bytes, blockOf(d.addr)->cpu + offsetOf(d.addr)); ok("to buffer");
}
void CmdBuf::dispatchCompute(u32 x, u32 y, u32 z) { glDispatchCompute(x, y, z); glMemoryBarrier(GL_ALL_BARRIER_BITS); ok("dispatch"); }
void CmdBuf::dispatchComputeIndirect(DkGpuAddr a) { glFinish(); glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, blockOf(a)->buffer); glDispatchComputeIndirect(offsetOf(a)); glMemoryBarrier(GL_ALL_BARRIER_BITS); ok("indirect"); }
void CmdBuf::draw(DkPrimitive, u32 n, u32 instances, u32, u32) { CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE); glEnable(GL_SCISSOR_TEST); if (!g_vao) bindVtxAttribState({}); glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, n, instances); ok("draw"); }
void CmdBuf::pushConstants(DkGpuAddr a, u32, u32 offset, u32 size, const void* data) { pushData(a + offset, data, size); }
void CmdBuf::pushData(DkGpuAddr a, const void* data, u32 size) { glFinish(); memcpy(blockOf(a)->cpu + offsetOf(a), data, size); }
void CmdBuf::setScissors(u32, List<DkScissor> l) { auto& s = *l.begin(); glScissor(s.x, s.y, s.width, s.height); }
void CmdBuf::setViewports(u32, List<DkViewport> l) { auto& v = *l.begin(); glViewport(v.x, v.y, v.width, v.height); }
}
GpuMemHeap::GpuMemHeap(dk::Device d, u32 size, u32 flags, u32) { Used = 0; BlockPool = nullptr; MemBlock.b = (new dk::UniqueMemBlock(dk::MemBlockMaker{d, size}.setFlags(flags).create()))->b; }
GpuMemHeap::~GpuMemHeap() {}
GpuMemHeap::Allocation GpuMemHeap::Alloc(u32 size, u32 align) { align = std::max<u32>(align, 512); Used = (Used + align - 1) / align * align; Allocation a{0, Used, size}; Used += size; if (Used > MemBlock.b->size) printf("heap of %u: %u asked, %u used\n", MemBlock.b->size, size, Used); CHECK(Used <= MemBlock.b->size); return a; }
void GpuMemHeap::Free(Allocation) {}
namespace Gfx
{
dk::Device Device; dk::Queue PresentQueue, EmuQueue; dk::CmdBuf PresentCmdBuf, EmuCmdBuf; dk::Swapchain Swapchain;
std::optional<GpuMemHeap> TextureHeap, ShaderCodeHeap, DataHeap;
static std::string g_shaders;
static std::map<std::string, dk::Shader> g_made;
void LoadShader(const char* path, dk::Shader& out)
{
    std::string name = path; name = name.substr(name.rfind('/') + 1); name.resize(name.size() - 5);
    if (g_made.count(name)) { out = g_made[name]; return; }
    for (auto& [ext, stage] : std::map<std::string, GLenum>{{"vert", GL_VERTEX_SHADER}, {"frag", GL_FRAGMENT_SHADER}, {"comp", GL_COMPUTE_SHADER}})
    {
        std::ifstream f(g_shaders + "/" + name + "." + ext); if (!f) continue;
        std::stringstream ss; ss << f.rdbuf(); std::string t = ss.str();
        auto swap = [&](const std::string& a, const std::string& b) { auto p = t.find(a); if (p != std::string::npos) t.replace(p, a.size(), b); };
        // The console runs 32 of them side by side and asks them all at once; here through shared memory, as melonDS 1.0 does.
        swap("#extension GL_ARB_shader_ballot : require", ""); swap("#extension GL_ARB_gpu_shader_int64 : require", "");
        if (t.find("#define BinCombined") != std::string::npos)
        {
            swap("layout (local_size_x = 32) in;\n\nbool BinPolygon", "layout (local_size_x = 32) in;\nshared uint mergedShared;\n\nbool BinPolygon");
            swap("int(gl_SubGroupInvocationARB)", "int(gl_LocalInvocationIndex); if (localIdx == 0) mergedShared = 0U; barrier()");
            swap("uint mergedMask = unpackUint2x32(ballotARB(binned)).x;", "if (binned) atomicOr(mergedShared, 1U << localIdx); barrier(); uint mergedMask = mergedShared;");
        }
        if (stage == GL_VERTEX_SHADER) swap("#version 460\n", "#version 460\nout gl_PerVertex { vec4 gl_Position; };\n");
        swap("#version 460", "#version 450"); // no difference for these
        const char* c = t.c_str(); out.stage = stage; out.program = glCreateShaderProgramv(stage, 1, &c);
        GLint good = 0; glGetProgramiv(out.program, GL_LINK_STATUS, &good);
        if (!good) { char log[4000]; glGetProgramInfoLog(out.program, sizeof(log), nullptr, log); printf("FAIL %s\n%s\n", name.c_str(), log); exit(1); }
        g_made[name] = out; return;
    }
    printf("FAIL no shader %s\n", name.c_str()); exit(1);
}
void WaitForFenceReady(dk::Fence&) {} void SignalFence(dk::Fence&) {}
}
void openGpu(const char* shaders)
{
    Gfx::g_shaders = shaders;
    EGLDisplay d = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr); CHECK(eglInitialize(d, nullptr, nullptr)); eglBindAPI(EGL_OPENGL_API);
    const EGLint a[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, a); CHECK(c); CHECK(eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c));
    printf("GPU: %s\n", glGetString(GL_RENDERER));
    glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
    Gfx::TextureHeap.emplace(Gfx::Device, 1024*1024*120, 0, 0); Gfx::DataHeap.emplace(Gfx::Device, 1024*1024*256, 0, 0);
}
std::vector<u32> readImage(const dk::Image& i) { std::vector<u32> v(i.l.w * i.l.h); const Fmt f = fmt(i.l.format); glGetTextureImage(i.texture, 0, f.format, f.type, v.size() * 4, v.data()); ok("read"); return v; }
