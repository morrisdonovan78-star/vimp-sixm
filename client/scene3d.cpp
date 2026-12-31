// scene3d.cpp: see scene3d.h.
#include "scene3d.h"
#include "slframe.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

#include "main.h"
#include "nui_surface.h"
#include "scene3d_shaders.h"

namespace scene3d {
namespace {
constexpr uint32_t kMeshes = 256, kPictures = 64, kThings = 4096, kCapsules = 96, kLights = 8, kFramesKept = 3;
constexpr uint32_t kSamples = 4;
constexpr DXGI_FORMAT kColour = DXGI_FORMAT_R8G8B8A8_UNORM, kDepth = DXGI_FORMAT_D32_FLOAT, kSeen = DXGI_FORMAT_R16G16_UNORM;

// ---- what the scripts gave (any thread, under g_lock) ----------------------------------------------------------
struct Mesh {
    std::vector<uint8_t> bytes;  // until it is with the GPU
    uint32_t count = 0;
    ID3D12Resource* buf = nullptr;
};
struct Picture {
    std::vector<std::vector<uint8_t>> mips;  // BGRA, until it is with the GPU
    uint32_t w = 0, h = 0;
    ID3D12Resource* tex = nullptr;
    bool fresh = false;
};
struct Shown {
    double origin[3] = {};
    std::vector<uint8_t> things, capsules, lights;
    float ambient[6] = {};
    bool on = false;
};
SRWLOCK g_lock = SRWLOCK_INIT;
Mesh g_mesh[kMeshes];
Picture g_pic[kPictures];
uint64_t g_meshKey[kMeshes]{}, g_picKey[kPictures]{};  // what was given, so the same thing given again is the same number
uint32_t g_nMesh = 1, g_nPic = 1;  // 0 means none
Shown g_shown;
std::atomic<bool> g_any{false};
std::atomic<bool> g_dead{false};   // something of the drawing failed: nothing more is tried this session

struct Lock {
    Lock() { AcquireSRWLockExclusive(&g_lock); }
    ~Lock() { ReleaseSRWLockExclusive(&g_lock); }
};
template <class T> void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// ---- the camera --------------------------------------------------------------------------------------------------
constexpr int kBuild = 1794606036;
constexpr uintptr_t kManager = 0xA94D9F0, kViews = 0xA94BBB0, kSlot = 0xA210CB8 + 0x5C, kStride = 0x730;
struct Camera {
    float a[16], b[16], c[16];
};
SRWLOCK g_camLock = SRWLOCK_INIT;
std::deque<Camera> g_cams;            // one for each frame of the game, the newest last
int64_t g_seq = 0;                    // the number of the newest
std::atomic<int64_t> g_hooks{0};      // pictures shown so far
std::atomic<int64_t> g_match{INT64_MIN};  // a picture's number plus this is its frame's (see "which frame's camera")
std::atomic<int> g_depth{0};
std::atomic<float> g_aspect{0.0f}, g_stretch{1.0f};
std::atomic<float> g_behind{-2.0f};   // a test's own choice, in frames; -2: as found out, -1: the measuring test
std::atomic<uint32_t> g_ticks{0};
std::atomic<int64_t> g_tickAt{0};

bool readCamera(Camera& out) {
    __try {
        const auto base = reinterpret_cast<uintptr_t>(getGameBase());
        if (!base) return false;
        uintptr_t v = *reinterpret_cast<const uintptr_t*>(base + kManager);
        if (v >= 0x10000 && v < 0x7FFFFFFFFFFF && !(v & 7)) v += 0x10;
        else {
            const int slot = *reinterpret_cast<const int*>(base + kSlot);
            if (slot < 0 || slot >= 16) return false;
            v = base + kViews + static_cast<uintptr_t>(slot) * kStride;
        }
        std::memcpy(out.a, reinterpret_cast<const void*>(v), 64);
        std::memcpy(out.b, reinterpret_cast<const void*>(v + 0x40), 64);
        std::memcpy(out.c, reinterpret_cast<const void*>(v + 0x80), 64);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    for (const float* m : {out.a, out.b, out.c})
        for (int i = 0; i < 16; ++i)
            if (!std::isfinite(m[i])) return false;
    return true;
}
// Column-major a * b.
void mul(const double* a, const double* b, double* o) {
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
}
// A camera as a matrix from the scene's origin to clip space, and the eye from that origin.
void project(const Camera& p, const double origin[3], float vp[16], float eye[3]) {
    double a[16], b[16], c[16], ba[16], m[16];
    for (int i = 0; i < 16; ++i) a[i] = p.a[i], b[i] = p.b[i], c[i] = p.c[i];
    mul(b, a, ba);
    for (int r = 0; r < 4; ++r) ba[12 + r] += ba[r] * origin[0] + ba[4 + r] * origin[1] + ba[8 + r] * origin[2];
    mul(c, ba, m);
    for (int i = 0; i < 16; ++i) vp[i] = static_cast<float>(m[i]);
    for (int i = 0; i < 3; ++i) eye[i] = static_cast<float>(-(ba[i * 4] * ba[12] + ba[i * 4 + 1] * ba[13] + ba[i * 4 + 2] * ba[14]));
}
// The one of the picture shown now.
bool cameraNow(const double origin[3], float vp[16], float eye[3]) {
    Camera p{};
    AcquireSRWLockShared(&g_camLock);
    const int64_t n = static_cast<int64_t>(g_cams.size());
    if (n) {
        const float own = g_behind.load(std::memory_order_relaxed);
        const int64_t match = g_match.load(std::memory_order_relaxed);
        int64_t d = g_depth.load(std::memory_order_relaxed);
        if (own >= 0) d = static_cast<int64_t>(own + 0.5f);
        else if (match != INT64_MIN) {
            const int64_t is = g_seq - (g_hooks.load(std::memory_order_relaxed) + match);
            if (is >= 0 && is < 5) d = is;
        }
        p = g_cams[static_cast<size_t>(std::clamp<int64_t>(n - 1 - d, 0, n - 1))];
    }
    ReleaseSRWLockShared(&g_camLock);
    if (!n) return false;
    if (p.c[0] != 0) g_aspect.store(std::fabs(p.c[5] / p.c[0]), std::memory_order_relaxed);
    project(p, origin, vp, eye);
    return true;
}

// ---- the drawing (the presenting thread only) ----------------------------------------------------------------------
struct FrameCb {
    float vp[16], eye[4], up[4], down[4], dep[4], dep2[4], past[16], past2[4], lightPos[kLights][4], lightCol[kLights][4], capA[kCapsules][4], capB[kCapsules][4];
};
struct Thing {
    uint32_t mesh, picture;
    float rows[12], tint[4], mat[4];
};
static_assert(sizeof(Thing) == kThingBytes);
struct Gone {
    ID3D12Resource* r;
    uint64_t fence;
};
struct Gpu {
    ID3D12Device* dev = nullptr;
    ID3D12RootSignature* root = nullptr;
    ID3D12PipelineState* solid = nullptr;
    ID3D12PipelineState* blend = nullptr;
    ID3D12DescriptorHeap *srv = nullptr, *rtv = nullptr, *dsv = nullptr;
    ID3D12Resource *colour = nullptr, *depth = nullptr, *flat = nullptr;
    ID3D12Resource *seen = nullptr, *was[2] = {};  // how open every place was to our things: this frame's, and the last two
    uint32_t nSeen = 0;                            // frames of it without a gap; 0: none
    uint64_t lastHook = 0;
    float lastVp[16] = {};
    double lastOrigin[3] = {};
    ID3D12Resource* frame[kFramesKept] = {};
    uint8_t* mapped[kFramesKept] = {};
    uint64_t used[kFramesKept] = {};
    uint32_t turn = 0, w = 0, h = 0, step = 0;
    std::vector<Gone> gone;
};
Gpu g;
slframe::Given g_given;                // of the picture that comes next
constexpr uint64_t kCbAt = 0, kThingsAt = 8192, kFrameBytes = kThingsAt + kThings * 80 + 8 * 8192;
static_assert(sizeof(FrameCb) <= kThingsAt);

bool bad(const char* what, HRESULT hr) {
    g_dead.store(true, std::memory_order_release);
    char t[160];
    std::snprintf(t, sizeof t, "solid things: %s failed (0x%08lX); a resource's page shows them instead", what, static_cast<unsigned long>(hr));
    nuisurf::note(t);
    return false;
}
#define TRY(call, what) do { const HRESULT hr_ = (call); if (FAILED(hr_)) return bad(what, hr_); } while (0)

bool buffer(uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, ID3D12Resource** out) {
    D3D12_HEAP_PROPERTIES hp{type};
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(out)), "a buffer");
    return true;
}
void barrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{};
    x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    l->ResourceBarrier(1, &x);
}
bool pipeline(bool blend, ID3D12PipelineState** out) {
    const D3D12_INPUT_ELEMENT_DESC in[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = g.root;
    d.VS = {kScene3dVs, sizeof kScene3dVs};
    d.PS = {kScene3dPs, sizeof kScene3dPs};
    d.InputLayout = {in, 4};
    auto& b = d.BlendState.RenderTarget[0];
    b.BlendEnable = blend;
    b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
    b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    b.LogicOp = D3D12_LOGIC_OP_NOOP;
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.BlendState.IndependentBlendEnable = TRUE;
    d.BlendState.RenderTarget[1] = b;
    d.BlendState.RenderTarget[1].BlendEnable = FALSE;
    d.BlendState.RenderTarget[1].RenderTargetWriteMask = blend ? 0 : D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = TRUE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = blend ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 2;
    d.RTVFormats[0] = kColour;
    d.RTVFormats[1] = kSeen;
    d.DSVFormat = kDepth;
    d.SampleDesc.Count = kSamples;
    TRY(g.dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(out)), "the pipeline");
    return true;
}
bool heap(D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, bool seen, ID3D12DescriptorHeap** out) {
    const D3D12_DESCRIPTOR_HEAP_DESC d{t, n, seen ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    TRY(g.dev->CreateDescriptorHeap(&d, IID_PPV_ARGS(out)), "a descriptor heap");
    return true;
}
bool start(ID3D12Device* dev) {
    g.dev = dev;
    dev->AddRef();
    using Serialize = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
    const auto serialize = reinterpret_cast<Serialize>(GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature"));
    if (!serialize) return bad("D3D12SerializeRootSignature", E_NOINTERFACE);
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    const D3D12_DESCRIPTOR_RANGE range2{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 2, 0, 0};
    D3D12_ROOT_PARAMETER p[5] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[0].Descriptor = {0, 0};
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[1].Constants = {1, 0, 1};
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    p[2].Descriptor = {1, 0};
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[3].DescriptorTable = {1, &range};
    p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[4].DescriptorTable = {1, &range2};
    p[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC two[2] = {};
    D3D12_STATIC_SAMPLER_DESC& s = two[0];
    s.Filter = D3D12_FILTER_ANISOTROPIC;
    s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    s.MaxAnisotropy = 8;
    s.MaxLOD = D3D12_FLOAT32_MAX;
    s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    two[1] = s;
    two[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    two[1].AddressU = two[1].AddressV = two[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    two[1].ShaderRegister = 1;
    const D3D12_ROOT_SIGNATURE_DESC rd{5, p, 2, two, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ID3DBlob *blob = nullptr, *err = nullptr;
    const HRESULT hs = serialize(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
    release(err);
    if (FAILED(hs)) return bad("the root signature", hs);
    const HRESULT hr = dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.root));
    release(blob);
    if (FAILED(hr)) return bad("the root signature", hr);
    if (!pipeline(false, &g.solid) || !pipeline(true, &g.blend) || !heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kPictures + kFramesKept * 2, true, &g.srv) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, false, &g.rtv) || !heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false, &g.dsv))
        return false;
    g.step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (uint32_t i = 0; i < kFramesKept; ++i) {
        if (!buffer(kFrameBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &g.frame[i])) return false;
        const D3D12_RANGE none{0, 0};
        TRY(g.frame[i]->Map(0, &none, reinterpret_cast<void**>(&g.mapped[i])), "Map");
    }
    // Picture 0 is plain white.
    Picture& w = g_pic[0];
    w.w = w.h = 1;
    w.mips = {{255, 255, 255, 255}};
    w.fresh = true;
    return true;
}
bool targets(uint32_t w, uint32_t h, uint64_t fenceNow) {
    if (g.colour && g.w == w && g.h == h) return true;
    for (auto** r : {&g.colour, &g.depth, &g.flat, &g.seen, &g.was[0], &g.was[1]}) {
        if (*r) g.gone.push_back({*r, fenceNow});
        *r = nullptr;
    }
    const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Format = kColour;
    d.SampleDesc.Count = kSamples;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{};
    cv.Format = kColour;
    TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g.colour)), "the picture's memory");
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_NONE;
    TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g.flat)), "the picture's memory");
    d.Format = kSeen;
    for (auto*& r : g.was) TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&r)), "the picture's memory");
    d.SampleDesc.Count = kSamples;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    cv.Format = kSeen;
    TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g.seen)), "the picture's memory");
    g.nSeen = 0;
    d.Format = kDepth;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    cv.Format = kDepth;
    TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, IID_PPV_ARGS(&g.depth)), "the depth's memory");
    g.dev->CreateRenderTargetView(g.colour, nullptr, g.rtv->GetCPUDescriptorHandleForHeapStart());
    auto second = g.rtv->GetCPUDescriptorHandleForHeapStart();
    second.ptr += g.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    g.dev->CreateRenderTargetView(g.seen, nullptr, second);
    g.dev->CreateDepthStencilView(g.depth, nullptr, g.dsv->GetCPUDescriptorHandleForHeapStart());
    g.w = w;
    g.h = h;
    return true;
}
// Meshes and pictures not yet with the GPU, a few a frame.
bool upload(ID3D12GraphicsCommandList* l, uint64_t fenceNow) {
    size_t budget = 6u << 20;
    for (uint32_t i = 1; i < g_nMesh && budget; ++i) {
        Mesh& m = g_mesh[i];
        if (m.buf || m.bytes.empty()) continue;
        ID3D12Resource* up = nullptr;
        if (!buffer(m.bytes.size(), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &up)) return false;
        g.gone.push_back({up, fenceNow});
        void* p = nullptr;
        const D3D12_RANGE none{0, 0};
        TRY(up->Map(0, &none, &p), "Map");
        std::memcpy(p, m.bytes.data(), m.bytes.size());
        up->Unmap(0, nullptr);
        if (!buffer(m.bytes.size(), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, &m.buf)) return false;
        barrier(l, m.buf, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        l->CopyBufferRegion(m.buf, 0, up, 0, m.bytes.size());
        barrier(l, m.buf, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        budget -= std::min(budget, m.bytes.size());
        std::vector<uint8_t>().swap(m.bytes);
    }
    for (uint32_t i = 0; i < g_nPic && budget; ++i) {
        Picture& t = g_pic[i];
        if (!t.fresh) continue;
        t.fresh = false;
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = t.w;
        d.Height = t.h;
        d.DepthOrArraySize = 1;
        d.MipLevels = static_cast<UINT16>(t.mips.size());
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        TRY(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&t.tex)), "a picture");
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> fp(t.mips.size());
        UINT64 total = 0;
        g.dev->GetCopyableFootprints(&d, 0, d.MipLevels, 0, fp.data(), nullptr, nullptr, &total);
        ID3D12Resource* up = nullptr;
        if (!buffer(total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &up)) return false;
        g.gone.push_back({up, fenceNow});
        uint8_t* p = nullptr;
        const D3D12_RANGE none{0, 0};
        TRY(up->Map(0, &none, reinterpret_cast<void**>(&p)), "Map");
        for (size_t k = 0; k < fp.size(); ++k) {
            const auto& f = fp[k].Footprint;
            for (UINT y = 0; y < f.Height; ++y) std::memcpy(p + fp[k].Offset + size_t(y) * f.RowPitch, t.mips[k].data() + size_t(y) * f.Width * 4, size_t(f.Width) * 4);
            D3D12_TEXTURE_COPY_LOCATION to{}, from{};
            to.pResource = t.tex;
            to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            to.SubresourceIndex = static_cast<UINT>(k);
            from.pResource = up;
            from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint = fp[k];
            l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
        up->Unmap(0, nullptr);
        barrier(l, t.tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        auto at = g.srv->GetCPUDescriptorHandleForHeapStart();
        at.ptr += size_t(i) * g.step;
        g.dev->CreateShaderResourceView(t.tex, nullptr, at);
        budget -= std::min<size_t>(budget, static_cast<size_t>(total));
        std::vector<std::vector<uint8_t>>().swap(t.mips);
    }
    return true;
}
#undef TRY
}  // namespace

bool works() { return !g_dead.load(std::memory_order_acquire) && getGameVersion() == kBuild; }

static uint64_t keyOf(const void* v, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull ^ n;
    const uint8_t* p = static_cast<const uint8_t*>(v);
    for (; n >= 8; n -= 8, p += 8) {
        uint64_t w;
        memcpy(&w, p, 8);
        h = (h ^ w) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    for (; n; --n, ++p) h = (h ^ *p) * 0x100000001B3ull;
    return h ? h : 1;
}
static uint32_t known(const uint64_t* keys, uint32_t n, uint64_t key) {
    for (uint32_t i = 1; i < n; ++i)
        if (keys[i] == key) return i;
    return 0;
}

uint32_t mesh(const void* v, size_t n) {
    if (!v || !n || n % (kVertexBytes * 3) || n > (32u << 20)) return 0;
    const uint64_t key = keyOf(v, n);
    Lock lock;
    if (const uint32_t have = known(g_meshKey, g_nMesh, key)) return have;
    if (g_nMesh >= kMeshes) return 0;
    g_meshKey[g_nMesh] = key;
    Mesh& m = g_mesh[g_nMesh];
    m.bytes.assign(static_cast<const uint8_t*>(v), static_cast<const uint8_t*>(v) + n);
    m.count = static_cast<uint32_t>(n / kVertexBytes);
    return g_nMesh++;
}

uint32_t picture(const void* png, size_t n) {
    if (!png || !n || n > (32u << 20)) return 0;
    const uint64_t key = keyOf(png, n);
    {
        Lock lock;
        if (const uint32_t have = known(g_picKey, g_nPic, key)) return have;
    }
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* cv = nullptr;
    Picture t;
    std::vector<uint8_t> px;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (SUCCEEDED(hr)) hr = f->CreateStream(&st);
    if (SUCCEEDED(hr)) hr = st->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(png)), static_cast<DWORD>(n));
    if (SUCCEEDED(hr)) hr = f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &fr);
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&cv);
    if (SUCCEEDED(hr)) hr = cv->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = cv->GetSize(&t.w, &t.h);
    if (SUCCEEDED(hr) && (!t.w || !t.h || t.w > 4096 || t.h > 4096)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        px.resize(size_t(t.w) * t.h * 4);
        hr = cv->CopyPixels(nullptr, t.w * 4, static_cast<UINT>(px.size()), px.data());
    }
    release(cv);
    release(fr);
    release(dec);
    release(st);
    release(f);
    if (SUCCEEDED(co)) CoUninitialize();
    if (FAILED(hr)) return 0;
    // Smaller and smaller copies, colours weighted by how solid they are.
    uint32_t w = t.w, h = t.h;
    t.mips.push_back(std::move(px));
    while (w > 1 || h > 1) {
        const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        const std::vector<uint8_t>& s = t.mips.back();
        std::vector<uint8_t> d(size_t(nw) * nh * 4);
        for (uint32_t y = 0; y < nh; ++y)
            for (uint32_t x = 0; x < nw; ++x) {
                uint32_t c[3] = {}, a = 0;
                for (uint32_t j = 0; j < 2; ++j)
                    for (uint32_t i = 0; i < 2; ++i) {
                        const uint8_t* q = &s[(size_t(std::min(h - 1, y * 2 + j)) * w + std::min(w - 1, x * 2 + i)) * 4];
                        for (int k = 0; k < 3; ++k) c[k] += q[k] * q[3];
                        a += q[3];
                    }
                uint8_t* o = &d[(size_t(y) * nw + x) * 4];
                for (int k = 0; k < 3; ++k) o[k] = static_cast<uint8_t>(a ? c[k] / a : 0);
                o[3] = static_cast<uint8_t>(a / 4);
            }
        t.mips.push_back(std::move(d));
        w = nw;
        h = nh;
    }
    t.fresh = true;
    Lock lock;
    if (g_nPic >= kPictures) return 0;
    g_picKey[g_nPic] = key;
    g_pic[g_nPic] = std::move(t);
    return g_nPic++;
}

bool show(const double origin[3], const void* things, size_t nThings, const void* caps, size_t nCaps, const void* lights, size_t nLights, const float ambient[6]) {
    if (!works() || nThings % kThingBytes || nThings / kThingBytes > kThings || nCaps % kCapsuleBytes || nLights % kLightBytes) return false;
    Lock lock;
    std::memcpy(g_shown.origin, origin, sizeof g_shown.origin);
    auto put = [](std::vector<uint8_t>& to, const void* p, size_t n) { to.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); };
    put(g_shown.things, things, nThings);
    put(g_shown.capsules, caps, std::min<size_t>(nCaps, kCapsules * kCapsuleBytes));
    put(g_shown.lights, lights, std::min<size_t>(nLights, kLights * kLightBytes));
    std::memcpy(g_shown.ambient, ambient, sizeof g_shown.ambient);
    g_shown.on = nThings > 0;
    g_any.store(g_shown.on, std::memory_order_release);
    return true;
}
void clear() {
    Lock lock;
    g_shown.on = false;
    g_any.store(false, std::memory_order_release);
}
// What was given stays until the device goes: a resource that starts anew gives the same things again and gets the same
// numbers back (it used to fill the room for shapes after its third start, and what came last was not drawn).
void drop() { clear(); }
void behind(float frames) { g_behind.store(std::clamp(frames, -2.0f, 6.0f), std::memory_order_relaxed); }

void onTick() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    g_tickAt.store(c.QuadPart);
    g_ticks.fetch_add(1);
    if (!g_any.load(std::memory_order_acquire) || !works()) return;
    Camera k;
    if (!readCamera(k)) return;
    AcquireSRWLockExclusive(&g_camLock);
    g_cams.push_back(k);
    ++g_seq;
    while (g_cams.size() > 8) g_cams.pop_front();
    ReleaseSRWLockExclusive(&g_camLock);
}

void shown(IDXGISwapChain3* sc) {
    if (g_hooks.fetch_add(1, std::memory_order_relaxed) % 15 == 0) {
        HWND wnd = nullptr;
        RECT c{};
        DXGI_SWAP_CHAIN_DESC1 d{};
        if (SUCCEEDED(sc->GetHwnd(&wnd)) && GetClientRect(wnd, &c) && c.right > 0 && c.bottom > 0 && SUCCEEDED(sc->GetDesc1(&d)) && d.Height)
            g_stretch.store((float(d.Width) / d.Height) / (float(c.right) / c.bottom), std::memory_order_relaxed);
    }
    (void)sc;
}

ID3D12Resource* target() { return g.flat; }
void given(const slframe::Given& what) { g_given = what; }

// The camera the layer told for this very picture. False: none, or one that is not where the game's is.
bool cameraGiven(const slframe::Given& k, const double origin[3], float vp[16], float eye[3]) {
    if (!k.hasCam) return false;
    const float* m = k.toClip;  // rows, for a row of place
    if (std::fabs(m[11] - 1) > 0.01f || std::fabs(m[15]) > 0.01f || m[0] == 0) return false;
    for (int i = 0; i < 3; ++i) {
        eye[i] = static_cast<float>(double(k.pos[i]) - origin[i]);
        if (!std::isfinite(eye[i]) || std::fabs(eye[i]) > 200) return false;
    }
    for (int c = 0; c < 4; ++c) {
        double w = m[12 + c];
        for (int i = 0; i < 3; ++i) {
            const double a = double(k.right[i]) * m[c] + double(k.up[i]) * m[4 + c] + double(k.ahead[i]) * m[8 + c];
            vp[i * 4 + c] = static_cast<float>(a);
            w -= a * eye[i];
        }
        vp[12 + c] = static_cast<float>(w);
    }
    g_aspect.store(std::fabs(m[5] / m[0]), std::memory_order_relaxed);
    return true;
}
// How a depth of the game's is read by a shader; unknown: not.
DXGI_FORMAT depthView(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_R32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
        case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R16_UNORM: return DXGI_FORMAT_R16_UNORM;
        default: return DXGI_FORMAT_UNKNOWN;
    }
}

// ---- which frame's camera a picture was drawn with ------------------------------------------------------------------
// Between the script's turn and the picture shown lie 0 to 3 frames: it depends on the card, the load and frame
// generation, and it changes while playing. So it is read off the pictures themselves: the middle of each is copied, and
// from one to another it has to have moved as the camera did. Only one count of frames makes that come true whenever the
// view speeds up or slows down.
constexpr uint32_t kCropW = 768, kCropH = 384, kDown = 4, kLookW = kCropW / kDown, kLookH = kCropH / kDown, kPitch = kCropW * 4;
constexpr int kDepths = 5, kLooks = 4, kPast = 4;
struct Look {
    ID3D12Resource* buf = nullptr;
    const uint8_t* mapped = nullptr;
    uint64_t fence = 0;
    bool waits = false;
    int64_t hook = 0, seq = 0;
    int cams = 0;
    double origin[3] = {};
    float vp[kDepths][16], eye[kDepths][3];  // of the newest frame, the one before it...
    uint32_t w = 0, h = 0, format = 0;
};
struct Past {
    int64_t hook = -1, seq = 0;
    int cams = 0;
    double origin[3] = {};
    float vp[kDepths][16];
    uint8_t grey[kLookW * kLookH];
};
struct Guess {
    int64_t o;   // the frame's number less the picture's
    float bad;
    int seen;
};
Look g_look[kLooks];
Past g_past[kPast];
std::vector<Guess> g_guess;

// The part of the window the game's picture fills: it keeps its shape, with black at the sides or above and below.
void pictureIn(uint32_t w, uint32_t h, float& x, float& y, float& pw, float& ph) {
    pw = float(w), ph = float(h);
    // As a shape of the buffer's: that one is stretched over the window, whatever shape it has.
    const float a = g_aspect.load(std::memory_order_relaxed) * g_stretch.load(std::memory_order_relaxed);
    if (a > 0.3f && a < 6) {
        if (ph * a < pw) pw = std::floor(ph * a * 0.5f + 0.5f) * 2;
        else ph = std::floor(pw / a * 0.5f + 0.5f) * 2;
    }
    x = std::floor((w - pw) / 2), y = std::floor((h - ph) / 2);
}

void judge(const Look& k) {
    const int64_t seqAt = k.seq;
    Past& now = g_past[k.hook % kPast];
    now.hook = k.hook, now.seq = k.seq, now.cams = k.cams;
    std::memcpy(now.origin, k.origin, sizeof now.origin);
    std::memcpy(now.vp, k.vp, sizeof now.vp);
    for (uint32_t y = 0; y < kLookH; ++y)
        for (uint32_t x = 0; x < kLookW; ++x) {
            uint32_t s = 0;
            for (uint32_t j = 0; j < kDown; ++j) {
                const uint8_t* p = k.mapped + (y * kDown + j) * kPitch + x * kDown * 4;
                for (uint32_t i = 0; i < kDown; ++i, p += 4)
                    if (k.format == DXGI_FORMAT_R10G10B10A2_UNORM) { uint32_t v; std::memcpy(&v, p, 4); s += (v >> 12) & 255; }
                    else s += p[1];
            }
            now.grey[y * kLookW + x] = static_cast<uint8_t>(s / (kDown * kDown));
        }
    float px, py, pw, ph;
    pictureIn(k.w, k.h, px, py, pw, ph);
    const float left = float((k.w - kCropW) / 2), top = float((k.h - kCropH) / 2);
    for (const int back : {3, 1}) {
        const Past& old = g_past[((k.hook - back) % kPast + kPast) % kPast];
        if (old.hook != k.hook - back || std::memcmp(old.origin, k.origin, sizeof old.origin)) continue;
        struct Try { int64_t o; double sum; float midX, midY; };
        Try t[kDepths];
        int n = 0, many = 0;
        double inv[kDepths][9];
        const float* was[kDepths];
        const float* eye[kDepths];
        for (int d = 0; d < k.cams; ++d) {
            const int64_t o = seqAt - d - k.hook, e = old.seq - (old.hook + o);
            if (e < 0 || e >= old.cams) continue;
            // clip x, y and w of a point are zero at the eye, so three rows give every ray.
            const float* v = k.vp[d];
            const double m[9] = {v[0], v[4], v[8], v[1], v[5], v[9], v[3], v[7], v[11]};
            const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
            if (std::fabs(det) < 1e-9) continue;
            const double q[9] = {m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
                                 m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
                                 m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
            for (int i = 0; i < 9; ++i) inv[n][i] = q[i] / det;
            was[n] = old.vp[e], eye[n] = k.eye[d];
            t[n++] = {o, 0, 0, 0};
        }
        if (n < 2) continue;
        // Where a place of this picture was in the older one, for a camera of this try.
        const auto from = [&](int c, float sx, float sy, float& ox, float& oy) {
            const double nx = (left + sx * kDown - px) / pw * 2 - 1, ny = 1 - (top + sy * kDown - py) / ph * 2;
            const double* q = inv[c];
            double r[3] = {q[0] * nx + q[1] * ny + q[2], q[3] * nx + q[4] * ny + q[5], q[6] * nx + q[7] * ny + q[8]};
            const double* o = k.origin;
            (void)o;
            const float* e = eye[c];
            const double far_ = std::clamp(std::sqrt(double(e[0]) * e[0] + double(e[1]) * e[1] + double(e[2]) * e[2]), 0.7, 12.0);
            const double s = far_ / std::max(1e-9, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]));
            const double p[3] = {e[0] + r[0] * s, e[1] + r[1] * s, e[2] + r[2] * s};
            const float* v = was[c];
            const double cx = v[0] * p[0] + v[4] * p[1] + v[8] * p[2] + v[12], cy = v[1] * p[0] + v[5] * p[1] + v[9] * p[2] + v[13],
                         cw = v[3] * p[0] + v[7] * p[1] + v[11] * p[2] + v[15];
            if (cw < 0.01) return false;
            ox = float(((cx / cw + 1) / 2 * pw + px - left) / kDown);
            oy = float(((1 - cy / cw) / 2 * ph + py - top) / kDown);
            return true;
        };
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        bool ok = true;
        for (int c = 0; c < n && ok; ++c) {
            ok = from(c, kLookW / 2, kLookH / 2, t[c].midX, t[c].midY);
            lo[0] = std::min(lo[0], t[c].midX), hi[0] = std::max(hi[0], t[c].midX);
            lo[1] = std::min(lo[1], t[c].midY), hi[1] = std::max(hi[1], t[c].midY);
        }
        if (!ok || std::max(hi[0] - lo[0], hi[1] - lo[1]) < 0.8f) continue;  // every count would do as well
        for (float y = 3.5f; y < kLookH - 3; y += 5)
            for (float x = 3.5f; x < kLookW - 3; x += 5) {
                double diff[kDepths];
                bool all = true;
                for (int c = 0; c < n && all; ++c) {
                    float ox, oy;
                    all = from(c, x, y, ox, oy);
                    ox -= 0.5f, oy -= 0.5f;
                    if (!all || ox < 0 || oy < 0 || ox >= kLookW - 1 || oy >= kLookH - 1) { all = false; break; }
                    const int ix = int(ox), iy = int(oy);
                    const float fx = ox - ix, fy = oy - iy;
                    const uint8_t* a = old.grey + iy * kLookW + ix;
                    const float v = (a[0] * (1 - fx) + a[1] * fx) * (1 - fy) + (a[kLookW] * (1 - fx) + a[kLookW + 1] * fx) * fy;
                    diff[c] = std::min(30.0f, std::fabs(v - now.grey[int(y) * kLookW + int(x)]));
                }
                if (!all) continue;
                ++many;
                for (int c = 0; c < n; ++c) t[c].sum += diff[c];
            }
        if (many < 60) continue;
        double best = 1e9;
        for (int c = 0; c < n; ++c) best = std::min(best, t[c].sum);
        std::vector<Guess> next;
        for (int c = 0; c < n; ++c) {
            Guess u{t[c].o, 0, 0};
            for (const Guess& old_ : g_guess) if (old_.o == u.o) u = old_;
            u.bad = u.bad * 0.9f + std::min(1.0f, float(t[c].sum / std::max(best, many * 0.3) - 1));
            ++u.seen;
            next.push_back(u);
        }
        g_guess.swap(next);
        const Guess* top_ = &g_guess[0];
        for (const Guess& u : g_guess) if (u.bad < top_->bad) top_ = &u;
        const int64_t have = g_match.load(std::memory_order_relaxed);
        float mine = 1e9f;
        for (const Guess& u : g_guess) if (u.o == have) mine = u.bad;
        if (top_->o != have && top_->seen >= 4 && mine - top_->bad > 0.5f) {
            g_match.store(top_->o, std::memory_order_relaxed);
            g_depth.store(int(seqAt - k.hook - top_->o), std::memory_order_relaxed);
        }
        break;
    }
}

void watch(ID3D12GraphicsCommandList* l, ID3D12Resource* bb, uint32_t w, uint32_t h, uint32_t format, uint64_t fenceNow, uint64_t fenceDone) {
    if (!g_any.load(std::memory_order_acquire) || !works() || w < kCropW || h < kCropH) return;
    if (format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_B8G8R8A8_UNORM && format != DXGI_FORMAT_R10G10B10A2_UNORM) return;
    Lock lock;
    if (!g_shown.on || !g.dev) return;
    for (int i = 0; i < kLooks; ++i) {  // the oldest first
        Look* k = nullptr;
        for (Look& x : g_look) if (x.waits && x.fence <= fenceDone && (!k || x.hook < k->hook)) k = &x;
        if (!k) break;
        judge(*k);
        k->waits = false;
    }
    Look* k = nullptr;
    for (Look& x : g_look) if (!x.waits) { k = &x; break; }
    if (!k) return;
    if (!k->buf) {
        if (!buffer(uint64_t(kPitch) * kCropH, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, &k->buf)) return;
        void* p = nullptr;
        if (FAILED(k->buf->Map(0, nullptr, &p))) return release(k->buf);
        k->mapped = static_cast<const uint8_t*>(p);
    }
    Camera cams[kDepths];
    AcquireSRWLockShared(&g_camLock);
    k->cams = int(std::min<size_t>(kDepths, g_cams.size()));
    for (int d = 0; d < k->cams; ++d) cams[d] = g_cams[g_cams.size() - 1 - d];
    k->seq = g_seq;
    ReleaseSRWLockShared(&g_camLock);
    for (int d = 0; d < k->cams; ++d) project(cams[d], g_shown.origin, k->vp[d], k->eye[d]);
    std::memcpy(k->origin, g_shown.origin, sizeof k->origin);
    k->hook = g_hooks.load(std::memory_order_relaxed);
    k->w = w, k->h = h, k->format = format, k->fence = fenceNow, k->waits = true;
    barrier(l, bb, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = bb;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource = k->buf;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint.Footprint = {static_cast<DXGI_FORMAT>(format), kCropW, kCropH, 1, kPitch};
    const uint32_t x = (w - kCropW) / 2, y = (h - kCropH) / 2;
    const D3D12_BOX box{x, y, 0, x + kCropW, y + kCropH, 1};
    l->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    barrier(l, bb, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
}

bool record(ID3D12Device* dev, ID3D12GraphicsCommandList* l, uint32_t w, uint32_t h, uint64_t fenceNow, uint64_t fenceDone) {
    if (!g_any.load(std::memory_order_acquire) || !works()) return false;
    for (size_t i = 0; i < g.gone.size();)
        if (g.gone[i].fence <= fenceDone) {
            g.gone[i].r->Release();
            g.gone[i] = g.gone.back();
            g.gone.pop_back();
        } else ++i;
    Lock lock;
    if (!g_shown.on) return false;
    if (!g.dev && !start(dev)) return false;
    if (!targets(w, h, fenceNow) || !upload(l, fenceNow)) return false;
    const uint32_t f = g.turn % kFramesKept;
    if (g.used[f] > fenceDone) return false;
    FrameCb cb{};
    float eye[3];
    const slframe::Given is = g_given;
    g_given = {};
    const bool exact = cameraGiven(is, g_shown.origin, cb.vp, eye);
    if (!exact && !cameraNow(g_shown.origin, cb.vp, eye)) return false;
    // The picture's own depth: what of the game stands before our things hides them, to the pixel.
    bool deep = false;
    D3D12_RESOURCE_DESC dd{};
    if (exact && is.depth) {
        dd = is.depth->GetDesc();
        const DXGI_FORMAT seen = depthView(dd.Format);
        deep = seen != DXGI_FORMAT_UNKNOWN && dd.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && dd.SampleDesc.Count == 1 && !(dd.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = seen;
        v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2D.MipLevels = 1;
        auto at = g.srv->GetCPUDescriptorHandleForHeapStart();
        at.ptr += size_t(kPictures + f * 2) * g.step;
        if (deep) g.dev->CreateShaderResourceView(is.depth, &v, at);
        at.ptr += g.step;
        if (deep) g.dev->CreateShaderResourceView(g.was[g.turn & 1], nullptr, at);
    }
    float picX, picY, picW, picH;
    pictureIn(w, h, picX, picY, picW, picH);
    if (deep) {
        const float dw = is.width ? float(is.width) : float(dd.Width), dh = is.height ? float(is.height) : float(dd.Height);
        cb.dep[0] = 1, cb.dep[1] = is.toClip[14], cb.dep[2] = is.toClip[10];
        cb.dep2[0] = dw / picW, cb.dep2[1] = dh / picH, cb.dep2[2] = is.left - picX * dw / picW, cb.dep2[3] = is.top - picY * dh / picH;
        // The game moves every frame by part of a dot, another way each time (what its upscaler makes a sharp picture from). The
        // picture we lay over stands still, its depth does not: looked up where it was that frame, or every edge trembles.
        if (std::fabs(is.jitter[0]) <= 1.0f && std::fabs(is.jitter[1]) <= 1.0f) {
            cb.dep2[2] += is.jitter[0], cb.dep2[3] += is.jitter[1];
        }
    }
    // The last frame's camera: a place's own share of open and hidden is carried on from there.
    const uint64_t hook = g_hooks.load(std::memory_order_relaxed);
    if (!deep || hook - g.lastHook > 4) g.nSeen = 0;
    g.lastHook = hook;
    if (g.nSeen) {
        std::memcpy(cb.past, g.lastVp, sizeof cb.past);
        for (int c = 0; c < 4; ++c)
            for (int i = 0; i < 3; ++i) cb.past[12 + c] += static_cast<float>(double(g.lastVp[i * 4 + c]) * (g_shown.origin[i] - g.lastOrigin[i]));
        cb.past2[0] = picX / w, cb.past2[1] = picY / h, cb.past2[2] = picW / w, cb.past2[3] = picH / h;
        cb.dep[3] = 1;
    }
    std::memcpy(g.lastVp, cb.vp, sizeof g.lastVp);
    std::memcpy(g.lastOrigin, g_shown.origin, sizeof g.lastOrigin);
    static int told = -1;
    if (told != int(exact) + int(deep)) {
        told = int(exact) + int(deep);
        nuisurf::note(deep ? "solid things: with the picture's own camera and depth" : exact ? "solid things: with the picture's own camera" : "solid things: with the game's camera and the bodies' outlines");
    }
    std::memcpy(cb.eye, eye, 12);
    const size_t nCaps = g_shown.capsules.size() / kCapsuleBytes, nLights = g_shown.lights.size() / kLightBytes;
    cb.eye[3] = static_cast<float>(nCaps);
    for (size_t i = 0; i < nCaps; ++i) {
        float c[7];
        std::memcpy(c, &g_shown.capsules[i * kCapsuleBytes], sizeof c);
        const float a[4] = {c[0], c[1], c[2], c[6]}, b[4] = {c[3], c[4], c[5], 0};
        std::memcpy(cb.capA[i], a, 16);
        std::memcpy(cb.capB[i], b, 16);
    }
    for (size_t i = 0; i < nLights; ++i) {
        float c[7];
        std::memcpy(c, &g_shown.lights[i * kLightBytes], sizeof c);
        std::memcpy(cb.lightPos[i], c, 16);
        std::memcpy(cb.lightCol[i], c + 4, 12);
    }
    cb.up[3] = 0.12f, cb.down[3] = 0.4f;  // how much a new frame counts for an open or hidden share: at an edge, elsewhere
    cb.lightCol[0][3] = static_cast<float>(nLights);
    std::memcpy(cb.up, g_shown.ambient, 12);
    std::memcpy(cb.down, g_shown.ambient + 3, 12);
    std::memcpy(g.mapped[f] + kCbAt, &cb, sizeof cb);

    // Solid things by mesh and picture, so that many of a kind are one draw; see-through ones after them, in order.
    struct Run { uint32_t mesh, picture, first, count; bool blend; };
    std::vector<Run> runs;
    const size_t n = g_shown.things.size() / kThingBytes;
    std::vector<uint32_t> order;
    order.reserve(n);
    const auto thing = [&](uint32_t i) { Thing t; std::memcpy(&t, &g_shown.things[size_t(i) * kThingBytes], sizeof t); return t; };
    for (uint32_t i = 0; i < n; ++i) order.push_back(i);
    std::vector<uint64_t> keyOf(n);
    for (uint32_t i = 0; i < n; ++i) { const Thing t = thing(i); keyOf[i] = t.mesh & kBlend ? (1ull << 63) + i : (uint64_t(t.mesh) << 32 | t.picture); }
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return keyOf[a] < keyOf[b]; });
    uint32_t put = 0;
    for (const uint32_t i : order) {
        const Thing t = thing(i);
        const uint32_t id = t.mesh & ~kBlend;
        if (!id || id >= g_nMesh || !g_mesh[id].buf || t.picture >= g_nPic || !g_pic[t.picture].tex) continue;
        std::memcpy(g.mapped[f] + kThingsAt + size_t(put) * 80, t.rows, 80);
        const bool blend = (t.mesh & kBlend) != 0;
        if (runs.empty() || runs.back().mesh != id || runs.back().picture != t.picture || runs.back().blend != blend) runs.push_back({id, t.picture, put, 0, blend});
        ++runs.back().count;
        ++put;
    }
    if (runs.empty()) return false;

    const auto rtv = g.rtv->GetCPUDescriptorHandleForHeapStart();
    const auto dsv = g.dsv->GetCPUDescriptorHandleForHeapStart();
    const float none[4] = {};
    const D3D12_CPU_DESCRIPTOR_HANDLE both[2] = {rtv, {rtv.ptr + g.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)}};
    l->OMSetRenderTargets(2, both, FALSE, &dsv);
    l->ClearRenderTargetView(rtv, none, 0, nullptr);
    l->ClearRenderTargetView(both[1], none, 0, nullptr);
    l->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
    float px, py, pw, ph;
    pictureIn(w, h, px, py, pw, ph);
    const D3D12_VIEWPORT vp{px, py, pw, ph, 0, 1};
    const D3D12_RECT sr{LONG(px), LONG(py), LONG(px + pw), LONG(py + ph)};
    l->RSSetViewports(1, &vp);
    l->RSSetScissorRects(1, &sr);
    l->SetGraphicsRootSignature(g.root);
    l->SetDescriptorHeaps(1, &g.srv);
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto at = g.frame[f]->GetGPUVirtualAddress();
    l->SetGraphicsRootConstantBufferView(0, at + kCbAt);
    l->SetGraphicsRootShaderResourceView(2, at + kThingsAt);
    const auto was = static_cast<D3D12_RESOURCE_STATES>(is.state);
    const bool turnIt = deep && !(was & D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (deep) {
        if (turnIt) barrier(l, is.depth, was, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        is.depth->AddRef();
        g.gone.push_back({is.depth, fenceNow});
        auto at4 = g.srv->GetGPUDescriptorHandleForHeapStart();
        at4.ptr += UINT64(kPictures + f * 2) * g.step;
        l->SetGraphicsRootDescriptorTable(4, at4);
    }
    int state = -1;
    {
    for (const Run& r : runs) {
        if (state != int(r.blend)) l->SetPipelineState(r.blend ? g.blend : g.solid), state = int(r.blend);
        const Mesh& m = g_mesh[r.mesh];
        const D3D12_VERTEX_BUFFER_VIEW vb{m.buf->GetGPUVirtualAddress(), m.count * kVertexBytes, kVertexBytes};
        l->IASetVertexBuffers(0, 1, &vb);
        auto table = g.srv->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(r.picture) * g.step;
        l->SetGraphicsRootDescriptorTable(3, table);
        l->SetGraphicsRoot32BitConstant(1, r.first, 0);
        l->DrawInstanced(m.count, r.count, 0, 0);
    }
    }
    if (turnIt) barrier(l, is.depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, was);
    barrier(l, g.colour, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    barrier(l, g.flat, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    l->ResolveSubresource(g.flat, 0, g.colour, 0, kColour);
    barrier(l, g.colour, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    barrier(l, g.flat, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (deep) {
        ID3D12Resource* to = g.was[~g.turn & 1];
        barrier(l, g.seen, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        barrier(l, to, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST);
        l->ResolveSubresource(to, 0, g.seen, 0, kSeen);
        barrier(l, g.seen, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        barrier(l, to, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        ++g.nSeen;
    }
    g.used[f] = fenceNow;
    ++g.turn;
    static bool said = false;
    if (!said) said = true, nuisurf::note("solid things: drawn with the game's own camera");
    return true;
}

void forget(bool free) {
    Lock lock;
    auto drop = [free](auto*& p) {
        if (free) release(p);
        else p = nullptr;
    };
    // What was with the old device cannot be drawn on a new one, and the bytes are gone: nothing more this session.
    if (g.dev) g_dead.store(true, std::memory_order_release);
    for (auto& m : g_mesh) drop(m.buf);
    for (auto& t : g_pic) drop(t.tex);
    for (auto& r : g.frame) drop(r);
    for (Gone& x : g.gone) drop(x.r);
    for (Look& k : g_look) drop(k.buf), k = Look{};
    drop(g.colour), drop(g.depth), drop(g.flat), drop(g.seen), drop(g.was[0]), drop(g.was[1]), drop(g.solid), drop(g.blend), drop(g.root), drop(g.srv), drop(g.rtv), drop(g.dsv), drop(g.dev);
    g = Gpu{};
}
}  // namespace scene3d
