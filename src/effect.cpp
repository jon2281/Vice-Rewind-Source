#include "main.h"
#include "natives.h"

#include "effect.h"
#include "scene_guard.h"
#include "poses.h"
#include "world.h"

#include <d3d12.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>

#pragma comment(lib, "d3dcompiler.lib")

namespace effect {
namespace {

// ---- What the shader is told ----

constexpr int kCapsules = 15;
struct Capsule { float a[3], ra, b[3], rb; };  // metres from the eye, right, up and ahead; ra 0: none
struct Body { float box[4], colour[4]; Capsule caps[kCapsules]; };  // box: heights of the screen; colour[3]: how much of it is left
constexpr int kMostCars = 6;
struct Car { float mid[4], right[4], ahead[4], up[4], box[4], colour[4]; };  // from the eye; [3] of the axes: half its size that way
struct Scene {
    float world[4];  // colour, strength
    float width, height, count, focal;
    float maskWidth, maskHeight, nearest, wave;  // wave: how far the change has spread from the player, 0 to 1
    Body bodies[kMostCopies + 1];  // the player first, then the copies
    float carCount, spare[3];
    Car cars[kMostCars + 1];  // the one the player is in, then its copies
};

// Four passes. "who" runs at the size the game draws at and says whose each texel is: the game's own stencil has the exact
// shape of every person, hair and fingers too, and what hides them; the depth and the bones only tell one person from another.
// "across" and "down" blur the copies' colours: their glow outside, and how near the edge one is inside. "ps" puts it together.
const char kShader[] = R"(
struct Capsule { float4 a, b; };
struct Body { float4 box; float4 colour; Capsule caps[15]; };
struct Car { float4 mid, right, ahead, up, box, colour; };
cbuffer Scene : register(b0) { float4 world; float4 size; float4 mask; Body bodies[17]; float4 more; Car cars[7]; };
Texture2D<float4> scene : register(t0);
Texture2D<float> depth : register(t1);
Texture2D<uint2> stencil : register(t2);
Texture2D<uint> owners : register(t3);
Texture2D<float4> halfGlow : register(t4);
Texture2D<float4> glow : register(t5);
SamplerState smooth : register(s0);
float4 vs(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1); }
// A car has no mark of its own in the stencil: it is what stands in its box, less the ground under it.
uint carAt(float3 there, float2 p) {
    float best = 0;
    uint which = 0;
    for (int i = 0; i < (int)more.x; i++) {
        float4 box = cars[i].box;
        if (cars[i].up.w <= 0 || p.x < box.x || p.y < box.y || p.x > box.z || p.y > box.w) continue;
        float3 d = there - cars[i].mid.xyz;
        float high = dot(d, cars[i].up.xyz);
        float out_ = max(max(abs(dot(d, cars[i].right.xyz)) - cars[i].right.w, abs(dot(d, cars[i].ahead.xyz)) - cars[i].ahead.w), abs(high) - cars[i].up.w);
        if (out_ < best && high > 0.08 - cars[i].up.w) best = out_, which = i == 0 ? 1 : 17 + i;
    }
    return which;
}
float4 colourOf(uint b) { return b < 18 ? bodies[b - 1].colour : cars[b - 17].colour; }
// 0: nothing of ours, 1: the player and their car, 2 and up: the copies, 18 and up: the car's.
uint owner(int2 at) {
    uint kind = stencil.Load(int3(at, 0)).y;
    float z = depth.Load(int3(at, 0));
    bool person = kind == 0x41 || kind == 0x45;  // a person's skin and clothes, their hair
    if (z <= 0 || (!person && more.x < 1)) return 0;
    float2 p = ((at + 0.5) / mask.xy - float2(0.5, 0)) * float2(size.x / size.y, 1);
    float3 there = float3(p.x, 0.5 - p.y, size.w) * (mask.z / z / size.w);
    if (!person) return carAt(there, p);
    float best = 1;
    uint who = 0;
    for (int b = 0; b < (int)size.z; b++) {
        float4 box = bodies[b].box;
        if (p.x < box.x || p.y < box.y || p.x > box.z || p.y > box.w) continue;
        // Farther than that from every bone: somebody else. The player's weapon is theirs too, and no copy has one.
        float most = b == 0 ? 0.35 : kind == 0x45 ? 0.25 : 0.12;
        for (int i = 0; i < 15; i++) {
            float4 a = bodies[b].caps[i].a, e = bodies[b].caps[i].b;
            if (a.w <= 0) continue;
            float3 d = e.xyz - a.xyz, q = there - a.xyz;
            float h = saturate(dot(q, d) / max(dot(d, d), 1e-6));
            float away = length(q - d * h) - lerp(a.w, e.w, h);
            if (away < min(best, most)) best = away, who = b + 1;
        }
    }
    return who ? who : carAt(there, p) == 1 ? 1 : 0;  // whoever rides along keeps their colours too
}
uint who(float4 pos : SV_Position) : SV_Target {
    int2 at = int2(pos.xy);
    // Hair is drawn with holes that the finished picture no longer has: there, what most of the texels around are.
    bool hair = false;
    int n;
    for (n = 0; n < 5; n++) hair = hair || stencil.Load(int3(at + int2(n == 1 ? -1 : n == 2, n == 3 ? -1 : n == 4), 0)).y == 0x45;
    if (hair) {
        uint near[9], most = 0;
        int votes = 0;
        for (n = 0; n < 9; n++) near[n] = owner(at + int2(n % 3 - 1, n / 3 - 1));
        for (n = 0; n < 9; n++) {
            int same = 0;
            for (int m = 0; m < 9; m++) same += near[m] == near[n];
            if (same > votes) votes = same, most = near[n];
        }
        if (most) return most;
    }
    uint me = owner(at);
    if (me) return me;
    // The game draws a fading copy with holes, up to three texels wide: they are the copy's too.
    for (n = 1; n < 4; n++) {
        uint l = owner(at - int2(n, 0)), u = owner(at - int2(0, n));
        if (l > 1 && l == owner(at + int2(n, 0))) return l;
        if (u > 1 && u == owner(at + int2(0, n))) return u;
    }
    return 0;
}
float4 across(float4 pos : SV_Position) : SV_Target {
    float4 sum = 0;
    float all = 0;
    for (int i = -12; i <= 12; i++) {
        float w = exp(-i * i / 28.0);
        int2 at = int2(pos.xy * 2 + float2(i * mask.y / 360, 0));
        uint b = owners.Load(int3(clamp(at, 0, int2(mask.xy) - 1), 0));
        if (b > 1) sum += float4(colourOf(b).rgb, 1) * colourOf(b).a * w;
        all += w;
    }
    return sum / all;
}
float4 down(float4 pos : SV_Position) : SV_Target {
    float4 sum = 0;
    float all = 0;
    for (int i = -12; i <= 12; i++) {
        float w = exp(-i * i / 28.0);
        sum += halfGlow.SampleLevel(smooth, (pos.xy * 2 + float2(0, i * mask.y / 360)) / mask.xy, 0) * w;
        all += w;
    }
    return sum / all;
}
static const float3 kLuma = float3(0.299, 0.587, 0.114);
float4 ps(float4 at : SV_Position) : SV_Target {
    float4 c = scene.Load(int3(at.xy, 0));
    float2 uv = at.xy / size.xy, wide = float2(size.x / size.y, 1), mid = uv - 0.5;
    // The change spreads from the player over the ground and the walls, the sky last.
    float z = depth.Load(int3(uv * mask.xy, 0)), ahead = min(mask.z / max(z, 1e-6), 400);
    float3 there = float3(mid.x * wide.x, -mid.y, size.w) * ahead / size.w, me = bodies[0].caps[0].a.xyz;
    float reach = 90 * mask.w * mask.w * mask.w, soft = 0.6 + reach * 0.35, away = min(length(there - me), 60);
    float in_ = smoothstep(reach + soft * 0.5, reach - soft * 0.5, away) * (mask.w > 0);
    float front = in_ * (1 - in_) * 4 * (1 - mask.w);
    // Behind the people: the picture bends where the front passes, and its colours part a little near the edges.
    float2 from = me.z > 0.1 ? uv - (float2(me.x, -me.y) * size.w / me.z / wide + 0.5) : mid;
    float2 bend = uv - from * front * 0.05, part = mid * dot(mid, mid) * 0.007 * in_;
    float3 seen = float3(scene.SampleLevel(smooth, bend + part, 0).r, scene.SampleLevel(smooth, bend, 0).g, scene.SampleLevel(smooth, bend - part, 0).b);
    // Graded, not painted over: as bright as it was, some of its own colours left, lights nearly white.
    float lit = dot(seen, kLuma);
    float3 tint = lerp(1, world.rgb, 0.42);
    tint /= dot(tint, kLuma);
    float3 graded = lerp(lit, seen, 0.45) * lerp(tint, 1, smoothstep(0.25, 0.9, lit)) + world.rgb * 0.012;
    graded *= 1 - dot(mid, mid) * 0.7;
    float3 behind = lerp(seen, graded, world.a * in_) + world.rgb * front * 0.22;

    // The holes of a fading copy show as dots: evened out over four of the game's texels each way.
    float3 even = 0;
    for (int j = 0; j < 16; j++) even += scene.SampleLevel(smooth, uv + (float2(j & 3, j >> 2) - 1.5) / mask.xy, 0).rgb / 16;
    float4 around = glow.SampleLevel(smooth, uv, 0);
    float2 p = at.xy * mask.xy / size.xy - 0.5, k = smoothstep(0, 1, frac(p));
    float3 sum = 0;
    for (int i = 0; i < 4; i++) {
        int2 o = int2(i & 1, i >> 1);
        float2 w = lerp(1 - k, k, o);
        uint b = owners.Load(int3(clamp(int2(floor(p)) + o, 0, int2(mask.xy) - 1), 0));
        float3 mine = b == 1 ? c.rgb + around.rgb * 0.10 : behind + around.rgb * 0.55;
        if (b > 1) {
            // Made of light: a dim body that keeps its folds, and a bright edge.
            float4 mix = colourOf(b);
            float solid = smoothstep(0.75, 0.9, mix.a), light = dot(lerp(even, c.rgb, solid), kLuma);
            float3 under = lerp(lerp(even, dot(even, kLuma) * tint, 0.5 * world.a * in_), behind, solid);
            float edge = pow(saturate(1.9 - 1.9 * around.a / max(mix.a, 0.05)), 1.6);
            float3 body = mix.rgb * (0.10 + 0.85 * light);
            mine = lerp(under, body + lerp(mix.rgb, 1, 0.35) * edge * 0.7, mix.a);
        }
        sum += mine * w.x * w.y;
    }
    float grain = frac(52.9829189 * frac(dot(at.xy, float2(0.06711056, 0.00583715)))) - 0.5;  // hides the steps in the dark
    return float4(sum + grain / 255, c.a);
}
)";

// ---- The graphics card's side: on the thread that presents ----

std::mutex g_sceneLock;
Scene g_scene;
HMODULE g_mod = nullptr;

// Drawing at Present is too late: frame generation has by then made pictures between two real ones, which the shape of
// the people does not fit, and the map is on. So the effect goes on the game's own finished picture, in a command list of
// ours, sent when VODKA is about to copy that picture out: the frame's lists are all sent by then, VODKA's is not.
// Both textures are found by watching the barriers. The depth and stencil one is only read.
using BarrierFn = void (STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT, const D3D12_BARRIER_GROUP*);
BarrierFn g_barrier = nullptr;
int g_barrierHook = 0;
bool g_hookTried = false;
std::atomic<bool> g_want{false};  // the effect shows
struct Out { ID3D12Device* device = nullptr; ID3D12CommandQueue* queue = nullptr; int width = 0, height = 0; uint32_t format = 0; };
Out g_out;  // what Present says of the picture that goes out; the queue and the device are held
std::mutex g_depthLock;  // all of these
ID3D12Resource* g_depth = nullptr;  // held
ULONGLONG g_depthSeen = 0;
struct Picture { ID3D12Resource* texture = nullptr; bool fresh = false; };  // fresh: drawn by the game, not by us yet
Picture g_pictures[4];  // the game's finished pictures, in turn; only compared, never read through
int g_nextPicture = 0;

void STDMETHODCALLTYPE onBarrier(ID3D12GraphicsCommandList7* list, UINT count, const D3D12_BARRIER_GROUP* groups) {
    g_barrier(list, count, groups);
    if (!g_want.load(std::memory_order_relaxed)) return;
    for (UINT g = 0; g < count; g++) {
        if (groups[g].Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
        for (UINT i = 0; i < groups[g].NumBarriers; i++) {
            const D3D12_TEXTURE_BARRIER& b = groups[g].pTextureBarriers[i];
            if (!b.pResource) continue;
            const bool drawn = b.LayoutBefore == D3D12_BARRIER_LAYOUT_RENDER_TARGET && b.LayoutAfter == D3D12_BARRIER_LAYOUT_COMMON;
            // The game leaves its depth readable at the end of each frame; its other depth textures are of another shape or never whole.
            if (!drawn && (b.LayoutAfter != D3D12_BARRIER_LAYOUT_GENERIC_READ || b.Subresources.IndexOrFirstMipLevel != 0xFFFFFFFFu)) continue;
            const D3D12_RESOURCE_DESC d = b.pResource->GetDesc();
            if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) continue;
            std::lock_guard<std::mutex> lock(g_depthLock);
            if (!g_out.width) continue;
            if (drawn) {
                if (d.Width != static_cast<UINT64>(g_out.width) || d.Height != static_cast<UINT>(g_out.height) || d.Format != static_cast<DXGI_FORMAT>(g_out.format)) continue;
                Picture* mine = nullptr;
                for (Picture& q : g_pictures) if (q.texture == b.pResource) mine = &q;
                if (!mine) mine = &g_pictures[g_nextPicture++ % 4];
                *mine = {b.pResource, true};
                continue;
            }
            if (d.Format != DXGI_FORMAT_R32G8X24_TYPELESS || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
                std::fabs(static_cast<float>(d.Width) / d.Height * g_out.height / g_out.width - 1) > 0.02f) continue;
            const ULONGLONG now = GetTickCount64();
            // A smaller one of the same shape (reflections) counts only once the big one is no longer used.
            if (g_depth && g_depth != b.pResource && d.Width < g_depth->GetDesc().Width && now - g_depthSeen < 500) continue;
            g_depthSeen = now;
            if (g_depth == b.pResource) continue;
            b.pResource->AddRef();
            if (g_depth) g_depth->Release();
            g_depth = b.pResource;
        }
    }
}

// The queue the game's drawing goes to. Present's is another one with DLSS frame generation: Streamline's own.
using SignalFn = HRESULT (STDMETHODCALLTYPE*)(ID3D12CommandQueue*, ID3D12Fence*, UINT64);
SignalFn g_signal = nullptr;
int g_signalHook = 0;
thread_local ID3D12CommandQueue* t_queue = nullptr;  // the last this thread sent drawing to
HRESULT STDMETHODCALLTYPE onSignal(ID3D12CommandQueue* queue, ID3D12Fence* fence, UINT64 value) {
    if (g_want.load(std::memory_order_relaxed) && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) t_queue = queue;
    return g_signal(queue, fence, value);
}

using CopyFn = void (STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*);
CopyFn g_copyResource = nullptr;
int g_copyHook = 0;
void paint(ID3D12Resource* picture);
void STDMETHODCALLTYPE onCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* to, ID3D12Resource* from) {
    if (g_want.load(std::memory_order_relaxed)) {
        bool now = false;
        {
            std::lock_guard<std::mutex> lock(g_depthLock);
            for (Picture& q : g_pictures) if (q.texture == from && q.fresh) q.fresh = false, now = true;
        }
        if (now) paint(from);  // whose own copy comes back here, no longer fresh
    }
    g_copyResource(list, to, from);
}

constexpr int kViews = 6;  // textures the shader reads
constexpr DXGI_FORMAT kGlowFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr int kRing = 8;  // pictures the card may be behind by
constexpr UINT64 kSlot = (sizeof(Scene) + 255) & ~UINT64{255};
struct Gpu {
    ID3D12Device* device = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12CommandAllocator* room[kRing]{};
    ID3D12Fence* fence = nullptr;
    UINT64 sent = 0, done[kRing]{};
    ID3D12DescriptorHeap *heap = nullptr, *targets = nullptr;
    ID3D12Resource *copy = nullptr, *told = nullptr, *owners = nullptr, *halfGlow = nullptr, *glow = nullptr;
    ID3D12Resource* held[kRing]{};  // the game's depth textures the card may still be reading
    uint8_t* map = nullptr;
    int width = 0, height = 0, slot = 0;
    UINT maskWidth = 0, maskHeight = 0;
    uint32_t format = 0;
    bool failed = false;
} g_gpu;
int g_present;
std::mutex g_paintLock;  // g_gpu

template <class T> void drop(T*& p) { if (p) p->Release(); p = nullptr; }
// Once the card is through with them.
void dropAll() {
    for (int i = 0; g_gpu.fence && i < 100 && g_gpu.fence->GetCompletedValue() < g_gpu.sent; i++) Sleep(10);
    drop(g_gpu.halfGlow), drop(g_gpu.glow), drop(g_gpu.heap), drop(g_gpu.targets), drop(g_gpu.copy), drop(g_gpu.told), drop(g_gpu.owners);
    drop(g_gpu.list), drop(g_gpu.fence);
    for (int i = 0; i < kRing; i++) drop(g_gpu.held[i]), drop(g_gpu.room[i]);
    g_gpu = {};
}

bool compile(const char* entry, const char* target, ID3DBlob** out) {
    ID3DBlob* errors = nullptr;
    const HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &errors);
    if (errors) {
        if (FAILED(hr)) logLine((std::string("Rewind: the effect's shader: ") + static_cast<const char*>(errors->GetBufferPointer())).c_str());
        errors->Release();
    }
    return SUCCEEDED(hr);
}

// Made at the first picture after the plugin loads, on a thread of its own: at the first rewind the game would stop for it.
struct Pipes {
    ID3D12Device* device = nullptr;  // held
    uint32_t format = 0;
    ID3D12RootSignature* root = nullptr;
    ID3D12PipelineState *pipe = nullptr, *whoPipe = nullptr, *acrossPipe = nullptr, *downPipe = nullptr;
    bool ok = false;
} g_pipes;
std::thread g_making;
void dropPipes() {
    if (g_making.joinable()) g_making.join();
    drop(g_pipes.pipe), drop(g_pipes.whoPipe), drop(g_pipes.acrossPipe), drop(g_pipes.downPipe), drop(g_pipes.root), drop(g_pipes.device);
    g_pipes = {};
}
void makePipes() {
    auto* device = g_pipes.device;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kViews, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, params[1].DescriptorTable = {1, &range};
    D3D12_STATIC_SAMPLER_DESC sampler{D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP};
    sampler.MaxLOD = D3D12_FLOAT32_MAX, sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC rd{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    const auto serialize = reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature"));
    ID3DBlob *sig = nullptr, *vs = nullptr, *ps = nullptr, *who = nullptr, *across = nullptr, *down = nullptr;
    bool ok = serialize && SUCCEEDED(serialize(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) &&
              SUCCEEDED(device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&g_pipes.root))) &&
              compile("vs", "vs_5_0", &vs) && compile("ps", "ps_5_0", &ps) && compile("who", "ps_5_0", &who) &&
              compile("across", "ps_5_0", &across) && compile("down", "ps_5_0", &down);
    if (ok) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        d.pRootSignature = g_pipes.root;
        d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}, d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        d.SampleMask = UINT_MAX;
        d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID, d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        d.NumRenderTargets = 1, d.RTVFormats[0] = static_cast<DXGI_FORMAT>(g_pipes.format), d.SampleDesc.Count = 1;
        ok = SUCCEEDED(device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_pipes.pipe)));
        d.PS = {who->GetBufferPointer(), who->GetBufferSize()}, d.RTVFormats[0] = DXGI_FORMAT_R8_UINT;
        ok = ok && SUCCEEDED(device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_pipes.whoPipe)));
        d.PS = {across->GetBufferPointer(), across->GetBufferSize()}, d.RTVFormats[0] = kGlowFormat;
        ok = ok && SUCCEEDED(device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_pipes.acrossPipe)));
        d.PS = {down->GetBufferPointer(), down->GetBufferSize()};
        ok = ok && SUCCEEDED(device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_pipes.downPipe)));
    }
    drop(sig), drop(vs), drop(ps), drop(who), drop(across), drop(down);
    g_pipes.ok = ok;
}

bool build(const Out& p, UINT maskWidth, UINT maskHeight) {
    const ULONGLONG began = GetTickCount64();
    auto* device = p.device;
    if (g_making.joinable()) g_making.join();
    if (g_pipes.device != device || g_pipes.format != p.format) {
        dropPipes();
        device->AddRef();
        g_pipes.device = device, g_pipes.format = p.format;
        makePipes();
    }
    g_gpu.device = device, g_gpu.width = p.width, g_gpu.height = p.height, g_gpu.format = p.format, g_gpu.maskWidth = maskWidth, g_gpu.maskHeight = maskHeight;
    bool ok = g_pipes.ok;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kViews * kRing, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0}, td{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    ok = ok && SUCCEEDED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_gpu.heap))) && SUCCEEDED(device->CreateDescriptorHeap(&td, IID_PPV_ARGS(&g_gpu.targets)));
    D3D12_HEAP_PROPERTIES card{D3D12_HEAP_TYPE_DEFAULT}, up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC picture = D3D12_RESOURCE_DESC{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, static_cast<UINT64>(p.width), static_cast<UINT>(p.height), 1, 1, static_cast<DXGI_FORMAT>(p.format), {1, 0}};
    ok = ok && SUCCEEDED(device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &picture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g_gpu.copy)));
    const D3D12_RESOURCE_DESC owners{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, maskWidth, maskHeight, 1, 1, DXGI_FORMAT_R8_UINT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    ok = ok && SUCCEEDED(device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &owners, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g_gpu.owners)));
    D3D12_RESOURCE_DESC half = owners;
    half.Width = (maskWidth + 1) / 2, half.Height = (maskHeight + 1) / 2, half.Format = kGlowFormat;
    for (auto** to : {&g_gpu.halfGlow, &g_gpu.glow})
        ok = ok && SUCCEEDED(device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &half, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(to)));
    D3D12_RESOURCE_DESC buffer{D3D12_RESOURCE_DIMENSION_BUFFER, 0, kSlot * kRing, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    ok = ok && SUCCEEDED(device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_gpu.told))) &&
         SUCCEEDED(g_gpu.told->Map(0, nullptr, reinterpret_cast<void**>(&g_gpu.map)));
    if (ok) {  // the last of the four is the game's picture
        const SIZE_T first = g_gpu.targets->GetCPUDescriptorHandleForHeapStart().ptr, step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        device->CreateRenderTargetView(g_gpu.owners, nullptr, {first});
        device->CreateRenderTargetView(g_gpu.halfGlow, nullptr, {first + step});
        device->CreateRenderTargetView(g_gpu.glow, nullptr, {first + step * 2});
    }
    ok = ok && SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_gpu.fence)));
    for (auto*& r : g_gpu.room) ok = ok && SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&r)));
    ok = ok && SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_gpu.room[0], nullptr, IID_PPV_ARGS(&g_gpu.list))) && SUCCEEDED(g_gpu.list->Close());
    char line[160];
    snprintf(line, sizeof(line), "Rewind: the effect's drawing is %s in %llu ms (%dx%d, format %u, people at %ux%u)", ok ? "ready" : "OFF", GetTickCount64() - began, p.width, p.height, p.format, maskWidth, maskHeight);
    logLine(line);
    return ok;
}

// On the thread that presents, just before VODKA copies PICTURE out.
void paint(ID3D12Resource* picture) {
    std::lock_guard<std::mutex> painting(g_paintLock);
    Scene scene;
    {
        std::lock_guard<std::mutex> lock(g_sceneLock);
        if (g_scene.count <= 0) return;
        scene = g_scene;
    }
    ID3D12Resource* depth;
    Out out;
    {
        std::lock_guard<std::mutex> lock(g_depthLock);
        if (!g_depth || !t_queue) return;
        depth = g_depth, depth->AddRef();
        out = g_out, out.queue = t_queue;
    }
    const Out* p = &out;
    const D3D12_RESOURCE_DESC mask = depth->GetDesc();
    if (g_gpu.device != p->device || g_gpu.width != p->width || g_gpu.height != p->height || g_gpu.format != p->format || g_gpu.maskWidth != mask.Width || g_gpu.maskHeight != mask.Height) {
        dropAll();
        g_gpu.failed = !build(out, static_cast<UINT>(mask.Width), mask.Height);
    }
    if (g_gpu.failed) return void(depth->Release());
    const int slot = g_gpu.slot % kRing;
    if (g_gpu.fence->GetCompletedValue() < g_gpu.done[slot]) return void(depth->Release());  // the card is that late: this picture goes without
    g_gpu.slot++;
    auto* list = g_gpu.list;
    if (FAILED(g_gpu.room[slot]->Reset()) || FAILED(list->Reset(g_gpu.room[slot], nullptr))) return void(depth->Release());
    drop(g_gpu.held[slot]);
    g_gpu.held[slot] = depth;
    scene.width = static_cast<float>(p->width), scene.height = static_cast<float>(p->height);
    scene.maskWidth = static_cast<float>(mask.Width), scene.maskHeight = static_cast<float>(mask.Height);
    const UINT64 at = kSlot * slot;
    memcpy(g_gpu.map + at, &scene, sizeof(scene));

    const UINT step = g_gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const SIZE_T views = g_gpu.heap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T{step} * kViews * slot;
    const auto see = [&](int i, ID3D12Resource* r, DXGI_FORMAT format, UINT plane) {
        D3D12_SHADER_RESOURCE_VIEW_DESC v{format, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
        v.Texture2D.MipLevels = 1, v.Texture2D.PlaneSlice = plane;
        g_gpu.device->CreateShaderResourceView(r, &v, {views + SIZE_T{step} * i});
    };
    see(0, g_gpu.copy, static_cast<DXGI_FORMAT>(p->format), 0);
    see(1, depth, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, 0);
    see(2, depth, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, 1);
    see(3, g_gpu.owners, DXGI_FORMAT_R8_UINT, 0);
    see(4, g_gpu.halfGlow, kGlowFormat, 0);
    see(5, g_gpu.glow, kGlowFormat, 0);

    const auto turn = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &b);
    };
    const auto draw = [&](ID3D12PipelineState* pipe, SIZE_T target, float w, float h) {
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv{target};
        const D3D12_VIEWPORT area{0, 0, w, h, 0, 1};
        const D3D12_RECT cut{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &area);
        list->RSSetScissorRects(1, &cut);
        list->SetPipelineState(pipe);
        list->DrawInstanced(3, 1, 0, 0);
    };
    const SIZE_T target = g_gpu.targets->GetCPUDescriptorHandleForHeapStart().ptr, next = g_gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV), last = target + next * 3;
    g_gpu.device->CreateRenderTargetView(picture, nullptr, {last});
    turn(picture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
    turn(g_gpu.copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(g_gpu.copy, picture);
    turn(g_gpu.copy, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    turn(picture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    list->SetDescriptorHeaps(1, &g_gpu.heap);
    list->SetGraphicsRootSignature(g_pipes.root);
    list->SetGraphicsRootConstantBufferView(0, g_gpu.told->GetGPUVirtualAddress() + at);
    list->SetGraphicsRootDescriptorTable(1, {g_gpu.heap->GetGPUDescriptorHandleForHeapStart().ptr + UINT64{step} * kViews * slot});
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto fill = [&](ID3D12Resource* r, ID3D12PipelineState* pipe, SIZE_T to) {
        const D3D12_RESOURCE_DESC d = r->GetDesc();
        turn(r, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        draw(pipe, to, static_cast<float>(d.Width), static_cast<float>(d.Height));
        turn(r, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    };
    fill(g_gpu.owners, g_pipes.whoPipe, target);
    fill(g_gpu.halfGlow, g_pipes.acrossPipe, target + next);
    fill(g_gpu.glow, g_pipes.downPipe, target + next * 2);
    draw(g_pipes.pipe, last, scene.width, scene.height);
    turn(picture, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
    if (FAILED(list->Close())) return void((g_gpu.failed = true, logLine("Rewind: the effect's drawing is OFF, its commands were refused")));
    ID3D12CommandList* lists[] = {list};
    out.queue->ExecuteCommandLists(1, lists);
    out.queue->Signal(g_gpu.fence, g_gpu.done[slot] = ++g_gpu.sent);
}

void watchBarriers(ID3D12GraphicsCommandList* list) {
    if (g_hookTried) return;
    g_hookTried = true;
    {
        std::lock_guard<std::mutex> painting(g_paintLock);
        g_out.device->AddRef();
        g_pipes.device = g_out.device, g_pipes.format = g_out.format;
        g_making = std::thread(makePipes);
    }
    ID3D12GraphicsCommandList7* list7 = nullptr;
    if (SUCCEEDED(list->QueryInterface(IID_PPV_ARGS(&list7)))) {
        constexpr int kCopyResource = 17, kBarrier = 80;  // places in ID3D12GraphicsCommandList7's table of functions
        constexpr int kSignal = 14;  // in ID3D12CommandQueue's
        g_signalHook = hookInstall(g_mod, (*reinterpret_cast<void***>(g_out.queue))[kSignal], reinterpret_cast<void*>(&onSignal), reinterpret_cast<void**>(&g_signal), nullptr, 0);
        void** table = *reinterpret_cast<void***>(list7);
        g_copyHook = hookInstall(g_mod, table[kCopyResource], reinterpret_cast<void*>(&onCopy), reinterpret_cast<void**>(&g_copyResource), nullptr, 0);
        g_barrierHook = hookInstall(g_mod, table[kBarrier], reinterpret_cast<void*>(&onBarrier), reinterpret_cast<void**>(&g_barrier), nullptr, 0);
        list7->Release();
    }
    if (!g_barrierHook || !g_copyHook || !g_signalHook) logLine("Rewind: the effect is OFF, no way to the game's picture");
}

// Draws nothing: says where the picture goes.
void onPresent(const VhPresent* p, void*) {
    {
        std::lock_guard<std::mutex> lock(g_depthLock);
        auto* device = static_cast<ID3D12Device*>(p->device);
        auto* queue = static_cast<ID3D12CommandQueue*>(p->queue);
        if (g_out.queue != queue || g_out.device != device) {
            device->AddRef(), queue->AddRef();
            drop(g_out.device), drop(g_out.queue);
        }
        g_out = {device, queue, p->width, p->height, p->format};
    }
    watchBarriers(static_cast<ID3D12GraphicsCommandList*>(p->commandList));
}

// ---- The copies: on the script thread ----

struct Copy {
    Entity ped;  // or a car
    State then;
    double age = -1;  // seconds since it was left behind, under 0: not in use
    bool shown = false;
    float seen = 0;  // seconds since it came into sight
    float life = 1, clear = 0;  // seconds; metres the player must be away for it to show, so that one is not inside the other
};
std::wstring g_file;
Settings g_set;
Copy g_copies[kMostCopies];
Copy g_cars[kMostCars];
Entity g_carOf;  // the car they are copies of
Vector3 g_carLast;
Vector3 g_last;
float g_world = 0;  // how far the world's colour has come in
bool g_running, g_placed, g_carPlaced;

// The bones that tell one person from another, from, to, and how thick there (metres). Read in game: the two heroes' own skeleton.
struct Limb { uint16_t a, b; float ra, rb; };
constexpr Limb kLimbs[kCapsules] = {
    {1, 112, 0.152f, 0.138f}, {112, 113, 0.132f, 0.062f}, {113, 224, 0.055f, 0.085f}, {224, 250, 0.085f, 0.092f}, {115, 340, 0.048f, 0.048f},
    {115, 116, 0.042f, 0.036f}, {116, 117, 0.035f, 0.029f}, {117, 153, 0.030f, 0.035f},
    {340, 341, 0.042f, 0.036f}, {341, 342, 0.035f, 0.029f}, {342, 357, 0.030f, 0.035f},
    {2, 3, 0.105f, 0.080f}, {3, 4, 0.075f, 0.070f}, {38, 39, 0.105f, 0.080f}, {39, 40, 0.075f, 0.070f}};

// The camera. The game's own native for this is a few centimetres off the picture.
struct View {
    Vector3 eye, ahead, right, up;
    float focal;  // heights of the screen for a metre one metre away
};
struct Lens { Vector3 pos, rot; float fov; };  // radians, degrees
std::optional<Lens> g_lens;  // the rewind's own camera, this frame only
struct { int frames = 0, carsLeft = 0, carsDrawn = 0; float apart = 0, turned = 0, fov = 0, nearLeast = 99, nearMost = 0; } g_told;  // for the log: how far the game's word is from it
View viewNow() {
    Lens lens{CAM::GET_FINAL_RENDERED_CAM_COORD(), CAM::GET_FINAL_RENDERED_CAM_ROT(2), CAM::GET_FINAL_RENDERED_CAM_FOV()};
    if (g_lens) {
        g_told.frames++;
        g_told.apart = std::max(g_told.apart, distance(lens.pos, g_lens->pos));
        g_told.turned = std::max(g_told.turned, std::fabs(std::remainder(lens.rot.z - g_lens->rot.z, 6.2831853f)));
        g_told.fov = std::max(g_told.fov, std::fabs(lens.fov - g_lens->fov));
        lens = *g_lens;
    }
    const Vector3 rot = lens.rot;
    const Quat q = turnOf(rot), back{-q.x, -q.y, -q.z, q.w};
    const auto axis = [&](float x, float y, float z) { const Quat v = q * Quat{x, y, z, 0} * back; return Vector3{v.x, v.y, v.z}; };
    return {lens.pos, axis(0, 1, 0), axis(1, 0, 0), axis(0, 0, 1),
            0.5f / std::tan(lens.fov * 3.14159265f / 360)};
}

// Where the game itself has the bones: it draws a hero a little smaller than the recorded skeleton.
void bones(Ped ped, const View& view, Body& out) {
    float box[4] = {1e6f, 1e6f, -1e6f, -1e6f};
    const auto find = [&](uint16_t id, float thick, float* to) {
        const Vector3 at = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(ped, id);
        const float x = at.x - view.eye.x, y = at.y - view.eye.y, z = at.z - view.eye.z;
        const auto along = [&](const Vector3& a) { return x * a.x + y * a.y + z * a.z; };
        to[0] = along(view.right), to[1] = along(view.up), to[2] = along(view.ahead);
        const float reach = thick + 0.35f, depth = to[2] - reach;  // as far as the shader looks
        if (to[2] < -reach) return;
        if (depth < kNear) return void((box[0] = box[1] = -1e6f, box[2] = box[3] = 1e6f));  // beside the eye: anywhere
        for (const float side : {-reach, reach}) {
            // the nearer it is the farther from the middle, so both ends of its depth count
            for (const float d : {depth, to[2] + reach}) {
                const float across = (to[0] + side) * view.focal / d, down = 0.5f - (to[1] + side) * view.focal / d;
                box[0] = std::min(box[0], across), box[2] = std::max(box[2], across);
                box[1] = std::min(box[1], down), box[3] = std::max(box[3], down);
            }
        }
    };
    for (int i = 0; i < kCapsules; i++) {
        Capsule& c = out.caps[i];
        find(kLimbs[i].a, c.ra = kLimbs[i].ra, c.a), find(kLimbs[i].b, c.rb = kLimbs[i].rb, c.b);
    }
    memcpy(out.box, box, sizeof(box));
}

void rgb(uint32_t c, float* out) { out[0] = (c >> 16 & 255) / 255.0f, out[1] = (c >> 8 & 255) / 255.0f, out[2] = (c & 255) / 255.0f; }

// U from 0, just left behind, to 1, the oldest.
void colourAt(float u, float* out) {
    if (g_set.rainbow) {
        const auto wave = [&](float shift) { return std::clamp(std::fabs(std::fmod(u * 5.0f + 3.5f + shift, 6.0f) - 3.0f) - 1.0f, 0.0f, 1.0f); };
        out[0] = wave(0), out[1] = wave(4), out[2] = wave(2);
        return;
    }
    float a[3], b[3];
    rgb(u < 0.5f ? g_set.from : g_set.middle, a), rgb(u < 0.5f ? g_set.middle : g_set.to, b);
    const float k = std::fmod(std::clamp(u, 0.0f, 0.999f) * 2, 1.0f);
    for (int i = 0; i < 3; i++) out[i] = a[i] + (b[i] - a[i]) * k;
}

struct Size { Vector3 low, high; bool ok = false; };  // of a model, in metres from its middle
Size g_carSize;  // the copies'
Size sizeOf(Entity car) {
    static Entity last{};
    static Size size;
    if (car == last) return size;
    last = car, size = {};
    alignas(16) float low[8] = {}, high[8] = {};
    vh::invoke<void>(0x2FAB58182347222Aull, vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car), reinterpret_cast<Any>(low), reinterpret_cast<Any>(high));
    size.low = {low[0], low[1], low[2]}, size.high = {high[0], high[1], high[2]};
    size.ok = true;
    for (int i = 0; i < 3; i++) size.ok = size.ok && std::isfinite(low[i]) && std::isfinite(high[i]) && high[i] - low[i] > 0.1f && high[i] - low[i] < 40;
    return size;
}

// ROOM: metres added all around, for what sticks out.
void boxOf(const Vector3& pos, const Vector3& rot, const Size& size, float room, const View& view, Car& out) {
    const Quat q = turnOf(rot), back{-q.x, -q.y, -q.z, q.w};
    const auto turned = [&](float x, float y, float z) { const Quat v = q * Quat{x, y, z, 0} * back; return Vector3{v.x, v.y, v.z}; };
    const auto seen = [&](const Vector3& v, float* to) {
        const Vector3* const axes[] = {&view.right, &view.up, &view.ahead};
        for (int i = 0; i < 3; i++) to[i] = v.x * axes[i]->x + v.y * axes[i]->y + v.z * axes[i]->z;
    };
    const Vector3 m = turned((size.low.x + size.high.x) / 2, (size.low.y + size.high.y) / 2, (size.low.z + size.high.z) / 2);
    seen(Vector3{pos.x + m.x - view.eye.x, pos.y + m.y - view.eye.y, pos.z + m.z - view.eye.z}, out.mid);
    seen(turned(1, 0, 0), out.right), seen(turned(0, 1, 0), out.ahead), seen(turned(0, 0, 1), out.up);
    out.right[3] = (size.high.x - size.low.x) / 2 + room, out.ahead[3] = (size.high.y - size.low.y) / 2 + room, out.up[3] = (size.high.z - size.low.z) / 2;
    float box[4] = {1e6f, 1e6f, -1e6f, -1e6f};
    for (int i = 0; i < 8; i++) {
        float c[3];
        for (int k = 0; k < 3; k++) c[k] = out.mid[k] + (i & 1 ? 1 : -1) * out.right[k] * out.right[3] + (i & 2 ? 1 : -1) * out.ahead[k] * out.ahead[3] + (i & 4 ? 1 : -1) * out.up[k] * out.up[3];
        if (c[2] < kNear) { box[0] = box[1] = -1e6f, box[2] = box[3] = 1e6f; break; }  // beside the eye: anywhere
        const float x = c[0] * view.focal / c[2], y = 0.5f - c[1] * view.focal / c[2];
        box[0] = std::min(box[0], x), box[2] = std::max(box[2], x), box[1] = std::min(box[1], y), box[3] = std::max(box[3], y);
    }
    memcpy(out.box, box, sizeof(box));
}

// Out of sight is under the ground: made invisible, the game lets them fade, ten times too slowly during a rewind.
void place(const Copy& c, bool show) {
    Vector3 at = c.then.pos;
    if (!show) at.z -= 40;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(c.ped, at, FALSE, FALSE, FALSE, 0.0f);
}
void hide(Copy& c) {
    c.age = -1;
    if (c.shown && ENTITY::DOES_ENTITY_EXIST(c.ped)) place(c, false);
    c.shown = false;
}

void removeCopy(Copy& c) {
    if (c.ped.valid() && ENTITY::DOES_ENTITY_EXIST(c.ped)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&c.ped));
    c = {};
}

// The same car with the same parts, once the player has settled in it. One at a time: each costs the game a little.
void keepCars(Ped me, double t) {
    static Entity in{};
    static double since = 0, again = 0;
    const Entity car = PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Entity{};
    if (!(car == in)) in = car, since = t;
    if (t - since < 2 || t < again) return;
    if (!(car == g_carOf)) {
        for (Copy& c : g_cars) if (c.age >= 0) return;  // still fading
        for (Copy& c : g_cars) removeCopy(c);
        g_carOf = car, g_carSize = car.valid() ? sizeOf(car) : Size{};
    }
    if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car) || world::railSpeed(car) || !g_carSize.ok) return;
    for (int i = 0; i < std::min(g_set.copies, kMostCars); i++) {
        Copy& c = g_cars[i];
        if (c.ped.valid() && ENTITY::DOES_ENTITY_EXIST(c.ped)) continue;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, TRUE);
        Vehicle made{};
        if (!spawnVehicle(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car), Vector3{at.x, at.y, at.z - 40}, 0, &made) || !made.valid()) {
            logLine("Rewind: the effect could not make a copy of the car");
            again = t + 10;
            return;
        }
        c = {};
        c.ped = made;
        ENTITY::SET_ENTITY_COLLISION(made, FALSE, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(made, TRUE);
        world::dress(made, world::partsOf(car));
        return;
    }
}

// Making a ped waits for the game: in a script of its own, so that the recording goes on. They then wait, unseen.
void keepCopies() {
    uint64_t dressed = 0;
    double again = 0;
    for (;; WAIT(250)) {
        if (vice_scene::blocked()) continue;
        const Ped me = PLAYER::PLAYER_PED_ID();
        const double t = GetTickCount64() / 1000.0;
        if (!g_running && g_set.kind == Kind::Sandevistan && me.valid() && !ENTITY::IS_ENTITY_DEAD(me)) keepCars(me, t);
        if (g_running || g_set.kind != Kind::Sandevistan || !me.valid() || ENTITY::IS_ENTITY_DEAD(me) || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) || t < again) continue;
        const uint64_t model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, me);
        VhWornPiece worn[64];
        uint64_t look = model;
        const int pieces = std::min(pedWorn(me, worn, 64), 64);
        for (int i = 0; i < pieces; i++) look = look * 1099511628211ull ^ worn[i].item;
        for (int i = 0; i < kMostCopies && !g_running && !vice_scene::blocked(); i++) {
            Copy& c = g_copies[i];
            const bool there = c.ped.valid() && ENTITY::DOES_ENTITY_EXIST(c.ped);
            if (there && (look != dressed || i >= g_set.copies) && c.age < 0) {
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&c.ped));
                c = {};
            } else if (there) continue;
            if (i >= g_set.copies || c.age >= 0) continue;
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            const uint32_t outfit = outfitSave(me);
            Ped made{};
            const bool ok = spawnPedOutfit(model, Vector3{at.x, at.y, at.z - 40}, 0, outfit, &made);
            if (outfit) outfitRelease(outfit);
            if (made.valid()) {
                c = {};
                c.ped = made;
                ENTITY::SET_ENTITY_COLLISION(made, FALSE, FALSE, FALSE);
                ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
                ENTITY::SET_ENTITY_INVINCIBLE(made, TRUE);
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(made, TRUE);
            }
            if (!ok) {
                logLine("Rewind: the effect could not make a copy of the player");
                again = t + 10;
                break;
            }
        }
        dressed = look;
    }
}

}  // namespace

Settings parse(const std::string& text) {
    Settings s;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        line = line.substr(0, line.find('#'));
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto trim = [](std::string v) {
            const size_t a = v.find_first_not_of(" \t\r"), b = v.find_last_not_of(" \t\r");
            return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
        };
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        const auto colour = [&](uint32_t& to) {
            char* end = nullptr;
            const unsigned long v = strtoul(value.c_str(), &end, 16);
            if (value.size() == 6 && end && !*end) to = static_cast<uint32_t>(v);
        };
        const auto number = [&](float least, float most, float& to) {
            char* end = nullptr;
            const float v = strtof(value.c_str(), &end);
            if (end != value.c_str() && std::isfinite(v)) to = std::clamp(v, least, most);
        };
        if (key == "effect" || key == "effet") s.kind = (value == "none" || value == "aucun") ? Kind::None : (value == "basic" || value == "basique") ? Kind::Basic : Kind::Sandevistan;
        else if (key == "style") {
            s.rainbow = value == "rgb";
            if (value == "red" || value == "rouge") s.world = 0xFF2020, s.from = 0xFFD020, s.middle = 0xFF7010, s.to = 0xFF1030;
        } else if (key == "background" || key == "fond") colour(s.world);
        else if (key == "copy_start" || key == "copie_debut") colour(s.from);
        else if (key == "copy_middle" || key == "copie_milieu") colour(s.middle);
        else if (key == "copy_end" || key == "copie_fin") colour(s.to);
        else if (key == "background_strength" || key == "force_fond") { float v = s.worldStrength * 100; number(0, 100, v), s.worldStrength = v / 100; }
        else if (key == "copies" || key == "nombre_copies") { float v = static_cast<float>(s.copies); number(0, kMostCopies, v), s.copies = static_cast<int>(v); }
        else if (key == "spacing" || key == "ecart") number(0.1f, 5, s.spacing);
        else if (key == "duration" || key == "duree") number(0.2f, 10, s.life);
    }
    return s;
}

static void load() {
    std::ifstream in(g_file);
    if (!in) {
        g_set = Settings{};
        std::ofstream(g_file) << "# Rewind visual effect. Save this file: changes take effect on the next rewind, no reload needed.\n"
                                 "# French keys (effet, force_fond, nombre_copies, ecart, duree, fond, copie_*) are also accepted.\n"
                                 "effect = sandevistan        # sandevistan, basic or none\n"
                                 "style = edgerunners         # edgerunners, red or rgb (rainbow)\n"
                                 "background_strength = 75    # 0 = normal world, 100 = solid tint\n"
                                 "copies = 8                  # 0 to 16\n"
                                 "spacing = 0.45              # metres between two copies\n"
                                 "duration = 1.6              # seconds before a copy fades\n"
                                 "# Custom colours (RRGGBB): remove the leading #.\n"
                                 "#background = 00FF60\n#copy_start = 2090FF\n#copy_middle = 20E0E0\n#copy_end = 40FF80\n";
        return;
    }
    std::stringstream all;
    all << in.rdbuf();
    g_set = parse(all.str());
}

void install(HMODULE module) {
    g_mod = module;
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(module, path, MAX_PATH);
    g_file = path;
    g_file = g_file.substr(0, g_file.find_last_of(L"\\/") + 1) + L"Rewind-effet.txt";
    load();
    g_present = presentRegister(onPresent, nullptr);
    if (!g_present) logLine("Rewind: the effect's drawing is OFF, no way into the frame");
}

void uninstall() {
    {
        std::lock_guard<std::mutex> lock(g_sceneLock);
        g_scene.count = 0;
    }
    if (g_present) presentUnregister(g_present);
    g_present = 0;
    g_want = false;
    if (g_signalHook) hookRemove(g_signalHook), g_signalHook = 0;
    if (g_copyHook) hookRemove(g_copyHook), g_copyHook = 0;
    if (g_barrierHook) hookRemove(g_barrierHook), g_barrierHook = 0;
    {
        std::lock_guard<std::mutex> painting(g_paintLock);
        dropAll();
        dropPipes();
        std::lock_guard<std::mutex> lock(g_depthLock);
        drop(g_depth), drop(g_out.device), drop(g_out.queue);
    }
    for (Copy& c : g_copies) removeCopy(c);
    for (Copy& c : g_cars) removeCopy(c);
    g_carOf = {};
}

void begin() {
    load();
    g_running = true, g_placed = g_carPlaced = false;
}
void clearTrail() {
    g_running = g_placed = g_carPlaced = false;
    g_world = 0;
    g_want = false;
    g_lens.reset();
    for (Copy& c : g_copies) { hide(c); c.then = {}; }
    for (Copy& c : g_cars) { hide(c); c.then = {}; }
    std::lock_guard<std::mutex> lock(g_sceneLock);
    g_scene = {};
}
void end() {
    g_running = false;
    char line[260];
    snprintf(line, sizeof(line), "Rewind: effect, %d car copies left behind, most drawn at once %d, own camera %d frames, the game's word of it off by up to %.2f m, %.3f rad, %.1f deg, near plane %.3f to %.3f m",
             g_told.carsLeft, g_told.carsDrawn, g_told.frames, g_told.apart, g_told.turned, g_told.fov, g_told.nearLeast, g_told.nearMost);
    logLine(line);
    g_told = {};
}
void seeFrom(const Vector3& pos, const Vector3& rot, float fov) { g_lens = Lens{pos, rot, fov}; }
Kind kind() { return g_set.kind; }

bool owns(const Entity& e) {
    for (const Copy& c : g_copies) if (c.ped.valid() && c.ped == e) return true;
    for (const Copy& c : g_cars) if (c.ped.valid() && c.ped == e) return true;
    return false;
}

// The next one left behind: a free copy, or the one that has been there the longest.
static void leave(Copy* copies, int count, const State& then, float life, float clear) {
    Copy* best = nullptr;
    for (int i = 0; i < count; i++) {
        Copy& c = copies[i];
        if (!c.ped.valid() || !ENTITY::DOES_ENTITY_EXIST(c.ped)) continue;
        if (!best || (best->age >= 0 && (c.age < 0 || c.age > best->age))) best = &c;
    }
    if (!best) return;
    best->then = then, best->age = 0, best->life = life, best->clear = clear;
    place(*best, best->shown = false);
    ENTITY::SET_ENTITY_ROTATION(best->ped, then.rot, 2, TRUE);
}

// Those in sight, a frame older. HERE: where what they are copies of is.
static std::vector<Copy*> grow(Copy* copies, int count, const Vector3& here, bool on, double dt) {
    std::vector<Copy*> trail;
    for (int i = 0; i < count; i++) {
        Copy& c = copies[i];
        if (c.age < 0) continue;
        c.age += dt;
        // Without the colour around them they would stand there as real ones.
        if (c.age > c.life || !on || g_world <= 0 || !ENTITY::DOES_ENTITY_EXIST(c.ped)) { hide(c); continue; }
        const bool show = distance(c.then.pos, here) > c.clear;
        if (show != c.shown) place(c, c.shown = show), c.seen = 0;
        c.seen += static_cast<float>(dt);
        if (show) trail.push_back(&c);
    }
    return trail;
}

static void paintCopy(const Copy& c, float* colour) {
    const float u = static_cast<float>(c.age / c.life);
    colourAt(u, colour);
    // Comes in once its clothes and hair have settled, goes slowly, and all go with the world's colour.
    const auto gentle = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
    colour[3] = 0.9f * gentle((c.seen - 0.05f) / 0.22f) * gentle((1 - u) * 1.3f) * gentle(g_world * 2);
    ENTITY::SET_ENTITY_ALPHA(c.ped, static_cast<int>(colour[3] * 255), FALSE);
}

void frame(Ped player, const State* then, const State* car, double dt) {
    const bool on = g_set.kind == Kind::Sandevistan;
    const float goal = on && then ? 1.0f : 0.0f, step = static_cast<float>(dt) * 1.5f;
    g_world += std::clamp(goal - g_world, -step, step);
    if (on && then && !then->vehicle.valid() && then->pose && (!g_placed || distance(then->pos, g_last) >= g_set.spacing)) {
        leave(g_copies, g_set.copies, *then, g_set.life, 0.45f);
        g_last = then->pos, g_placed = true;
    }
    const Entity seat = then ? then->vehicle : PED::IS_PED_IN_ANY_VEHICLE(player, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(player, FALSE) : Entity{};
    const Size size = seat.valid() && ENTITY::DOES_ENTITY_EXIST(seat) ? sizeOf(seat) : Size{};
    if (on && then && car && size.ok && seat == g_carOf) {
        // Far enough apart never to be one inside the other, and at speed so that the last goes as the next one comes.
        const int count = std::min(g_set.copies, kMostCars);
        const float life = g_set.life * 1.5f, length = size.high.y - size.low.y, fast = std::sqrt(car->vel.x * car->vel.x + car->vel.y * car->vel.y + car->vel.z * car->vel.z);
        if (count > 0 && (!g_carPlaced || distance(car->pos, g_carLast) >= std::max(length * 1.15f, fast * life / count))) {
            g_told.carsLeft++;
            leave(g_cars, count, *car, life, length * 0.95f);
            if (then->pose) leave(g_copies, g_set.copies, *then, life, length * 0.95f);  // at the wheel
            g_carLast = car->pos, g_carPlaced = true;
        }
    }
    const Vector3 here = then ? then->pos : ENTITY::GET_ENTITY_COORDS(player, TRUE);
    const std::vector<Copy*> trail = grow(g_copies, kMostCopies, here, on, dt), cars = grow(g_cars, kMostCars, car ? car->pos : here, on, dt);
    for (const Copy& c : g_copies) if (c.age >= 0) poses::hold(c.ped, c.then.pose, 1);
    static Scene scene;
    scene = {};
    if (g_world > 0 || !trail.empty() || !cars.empty()) {
        const View view = viewNow();
        rgb(g_set.world, scene.world);
        scene.world[3] = g_set.worldStrength;
        scene.wave = g_world;
        scene.focal = view.focal;
        const float nearest = vh::invoke<float>(0x5C1AA3DF0CD60C71ull);  // GET_FINAL_RENDERED_CAM_NEAR_CLIP
        g_told.nearLeast = std::min(g_told.nearLeast, nearest), g_told.nearMost = std::max(g_told.nearMost, nearest);
        scene.nearest = nearest > 0.005f && nearest < 2 ? nearest : kNear;
        bones(player, view, scene.bodies[0]);
        int n = 1;
        for (const Copy* c : trail) {
            Body& b = scene.bodies[n++];
            bones(c->ped, view, b);
            paintCopy(*c, b.colour);
        }
        scene.count = static_cast<float>(n);
        n = 1;
        if (size.ok) boxOf(ENTITY::GET_ENTITY_COORDS(seat, TRUE), ENTITY::GET_ENTITY_ROTATION(seat, 2), size, 0.15f, view, scene.cars[0]);
        for (const Copy* c : cars) {
            const Size& its = g_carSize;
            if (!its.ok) continue;
            if (c->then.wheelCount) world::writeWheels(c->ped, c->then.wheels, c->then.wheelCount, false);
            if (c->then.pose) poses::applyDirect(c->ped, c->then.pose);
            Car& b = scene.cars[n++];
            boxOf(c->then.pos, c->then.rot, its, 0.05f, view, b);
            paintCopy(*c, b.colour);
        }
        g_told.carsDrawn = std::max(g_told.carsDrawn, n - 1);
        scene.carCount = size.ok || n > 1 ? static_cast<float>(n) : 0;
    }
    g_lens.reset();
    g_want = scene.count > 0;
    std::lock_guard<std::mutex> lock(g_sceneLock);
    g_scene = scene;
}

void makeCopies() { keepCopies(); }

}  // namespace effect
