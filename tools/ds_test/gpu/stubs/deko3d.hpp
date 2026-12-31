#pragma once
// deko3d for a computer: the calls the two renderers of Prisma DS make, done with
// OpenGL at the moment they are made (it is not a recorder). The shaders are the
// same text the console's compiler gets.
#include <cstdint>
#include <cstddef>
#include <initializer_list>
#include <memory>
typedef uint64_t DkGpuAddr;
enum DkResult { DkResult_Success };
enum DkImageType { DkImageType_2D, DkImageType_2DArray, DkImageType_Buffer };
enum DkImageFormat { DkImageFormat_R8_Uint, DkImageFormat_R16_Uint, DkImageFormat_R32_Uint, DkImageFormat_RGBA16_Uint, DkImageFormat_RGBA8_Uint, DkImageFormat_RGBA8_Unorm, DkImageFormat_Z16 };
enum { DkImageFlags_UsageRender = 1, DkImageFlags_UsageLoadStore = 2, DkImageFlags_Usage2DEngine = 4, DkImageFlags_PitchLinear = 8 };
enum { DkMemBlockFlags_CpuUncached = 1, DkMemBlockFlags_GpuCached = 2, DkMemBlockFlags_Image = 4, DkMemBlockFlags_Code = 8 };
enum DkStage { DkStage_Vertex, DkStage_Fragment = 4, DkStage_Compute = 5 };
enum { DkStageFlag_GraphicsMask = 0x1F, DkStageFlag_Compute = 0x20 };
enum DkBarrier { DkBarrier_None, DkBarrier_Tiles, DkBarrier_Fragments, DkBarrier_Primitives, DkBarrier_Full };
enum { DkInvalidateFlags_Image = 1, DkInvalidateFlags_Shader = 2, DkInvalidateFlags_Descriptors = 4, DkInvalidateFlags_L2Cache = 16 };
enum DkPrimitive { DkPrimitive_TriangleStrip };
enum DkWrapMode { DkWrapMode_Repeat, DkWrapMode_MirroredRepeat, DkWrapMode_ClampToEdge };
enum DkImageSwizzle { DkImageSwizzle_Red, DkImageSwizzle_Green, DkImageSwizzle_Blue, DkImageSwizzle_Alpha };
typedef DkImageSwizzle DkSwizzle;
enum DkCompareOp { DkCompareOp_Never = 1, DkCompareOp_Less, DkCompareOp_Equal, DkCompareOp_Lequal, DkCompareOp_Greater, DkCompareOp_NotEqual, DkCompareOp_Gequal, DkCompareOp_Always };
enum DkLogicOp { DkLogicOp_Or };
enum { DkColorMask_R = 1, DkColorMask_RGBA = 15 };
enum DkVtxAttribSize { DkVtxAttribSize_4x16, DkVtxAttribSize_3x32, DkVtxAttribSize_1x32 };
enum DkVtxAttribType { DkVtxAttribType_Sint, DkVtxAttribType_Uint, DkVtxAttribType_Float };
enum { DK_IMAGE_DESCRIPTOR_ALIGNMENT = 32, DK_SAMPLER_DESCRIPTOR_ALIGNMENT = 32, DK_UNIFORM_BUF_ALIGNMENT = 256, DK_CMDMEM_ALIGNMENT = 4, DK_MEMBLOCK_ALIGNMENT = 0x1000, DK_SHADER_CODE_ALIGNMENT = 256, DK_SHADER_CODE_UNUSABLE_SIZE = 1024 };
struct DkViewport { float x, y, width, height, near, far; };
struct DkScissor { uint32_t x, y, width, height; };
struct DkImageRect { uint32_t x, y, z, width, height, depth; };
struct DkCopyBuf { DkGpuAddr addr; uint32_t rowLength, imageHeight; };
struct DkBufExtents { DkGpuAddr addr; uint32_t size; };
struct DkVtxAttribState { uint32_t bufferId, isFixed, offset; DkVtxAttribSize size; DkVtxAttribType type; uint32_t isBgra; };
struct DkVtxBufferState { uint32_t stride, divisor; };
typedef uint32_t DkResHandle; typedef uint32_t DkCmdList;
inline DkResHandle dkMakeImageHandle(uint32_t i) { return i; }
inline DkResHandle dkMakeTextureHandle(uint32_t i, uint32_t s) { return i | s << 20; }
struct DkImageDescriptor { uint32_t texture, target, format, pad[5]; };
struct DkSamplerDescriptor { uint32_t sampler, pad[7]; };
struct FakeBlock { uint32_t buffer = 0, size = 0; uint8_t* cpu = nullptr; DkGpuAddr base = 0; };
namespace dk
{
struct Device { void* there = nullptr; };
struct MemBlock
{
    FakeBlock* b = nullptr;
    explicit operator bool() const { return b != nullptr; }
    DkGpuAddr getGpuAddr() const { return b->base; }
    void* getCpuAddr() const { return b->cpu; }
    void destroy() {} // (at the end of the test)
};
struct UniqueMemBlock : MemBlock
{
    UniqueMemBlock() = default; UniqueMemBlock(MemBlock m) { b = m.b; }
    UniqueMemBlock(UniqueMemBlock&& o) { b = o.b; o.b = nullptr; }
    UniqueMemBlock& operator=(UniqueMemBlock&& o) { free(); b = o.b; o.b = nullptr; return *this; }
    ~UniqueMemBlock() { free(); }
    void free();
};
struct MemBlockMaker { uint32_t size; MemBlockMaker(Device, uint32_t s) : size(s) {} MemBlockMaker& setFlags(uint32_t) { return *this; } MemBlock create(); };
struct ImageLayout { DkImageType type = DkImageType_2D; DkImageFormat format = DkImageFormat_RGBA8_Unorm; uint32_t w = 0, h = 1, d = 1; uint32_t getSize() const; uint32_t getAlignment() const { return 512; } };
struct ImageLayoutMaker
{
    ImageLayout l; ImageLayoutMaker(Device) {}
    ImageLayoutMaker& setType(DkImageType t) { l.type = t; return *this; }
    ImageLayoutMaker& setFlags(uint32_t) { return *this; }
    ImageLayoutMaker& setFormat(DkImageFormat f) { l.format = f; return *this; }
    ImageLayoutMaker& setPitchStride(uint32_t) { return *this; }
    ImageLayoutMaker& setDimensions(uint32_t w, uint32_t h = 1, uint32_t d = 1) { l.w = w; l.h = h; l.d = d; return *this; }
    void initialize(ImageLayout& o) { o = l; }
};
struct Image { ImageLayout l; uint32_t texture = 0; void initialize(const ImageLayout& layout, MemBlock m, uint32_t offset); };
struct ImageView { const Image* i; ImageView(const Image& x) : i(&x) {} };
struct ImageDescriptor : DkImageDescriptor { void initialize(ImageView v, bool = false, bool = false); };
struct Sampler { DkWrapMode u = DkWrapMode_Repeat, v = DkWrapMode_Repeat; Sampler& setWrapMode(DkWrapMode a, DkWrapMode b) { u = a; v = b; return *this; } };
struct SamplerDescriptor : DkSamplerDescriptor { void initialize(const Sampler& s); };
struct Shader { uint32_t program = 0; uint32_t stage = 0; };
struct Fence { DkResult wait(int64_t = -1) { return DkResult_Success; } };
struct ColorState { ColorState& setBlendEnable(uint32_t, bool) { return *this; } ColorState& setLogicOp(DkLogicOp) { return *this; } };
struct ColorWriteState { };
struct DepthStencilState { bool test = true, write = true; DkCompareOp op = DkCompareOp_Less;
    DepthStencilState& setDepthTestEnable(bool e) { test = e; return *this; } DepthStencilState& setDepthWriteEnable(bool e) { write = e; return *this; } DepthStencilState& setDepthCompareOp(DkCompareOp o) { op = o; return *this; } };
struct CmdBuf
{
    template <class T> using List = std::initializer_list<T>;
    void clear() {} void addMemory(MemBlock, uint32_t, uint32_t) {} DkCmdList finishList() { return 1; }
    void signalFence(Fence&, bool = false) {} void waitFence(Fence&) {}
    void barrier(DkBarrier, uint32_t);
    void bindColorState(const ColorState&) {} void bindColorWriteState(const ColorWriteState&) {}
    void bindDepthStencilState(const DepthStencilState& s);
    void bindImageDescriptorSet(DkGpuAddr a, uint32_t); void bindSamplerDescriptorSet(DkGpuAddr a, uint32_t);
    void bindImages(DkStage, uint32_t first, List<DkResHandle>); void bindTextures(DkStage, uint32_t first, List<DkResHandle>);
    void bindRenderTargets(List<const ImageView*> c, const ImageView* d = nullptr);
    void bindShaders(uint32_t, List<const Shader*>);
    void bindStorageBuffers(DkStage, uint32_t first, List<DkBufExtents>);
    void bindUniformBuffer(DkStage, uint32_t id, DkGpuAddr a, uint32_t size);
    void bindVtxAttribState(List<DkVtxAttribState>); void bindVtxBuffer(uint32_t, DkGpuAddr, uint32_t); void bindVtxBufferState(List<DkVtxBufferState>);
    template <class... T> void clearColor(uint32_t, uint32_t, T...) { zero(); } void zero();
    void clearDepthStencil(bool, float, uint8_t, uint8_t);
    void copyBuffer(DkGpuAddr s, DkGpuAddr d, uint32_t n); void copyBufferToImage(DkCopyBuf s, ImageView d, DkImageRect r, uint32_t = 0); void copyImageToBuffer(ImageView s, DkImageRect r, DkCopyBuf d, uint32_t = 0);
    void discardColor(uint32_t) {} void discardDepthStencil() {}
    void dispatchCompute(uint32_t, uint32_t, uint32_t); void dispatchComputeIndirect(DkGpuAddr);
    void draw(DkPrimitive, uint32_t n, uint32_t instances, uint32_t, uint32_t);
    void pushConstants(DkGpuAddr a, uint32_t, uint32_t offset, uint32_t size, const void* data); void pushData(DkGpuAddr a, const void* data, uint32_t size);
    void setScissors(uint32_t, List<DkScissor>); void setViewports(uint32_t, List<DkViewport>);
};
struct Queue { void submitCommands(DkCmdList) {} void flush() {} void waitIdle() {} };
struct Swapchain {};
}
