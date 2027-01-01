#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <windowsx.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <xinput.h>
#include <dinput.h>
#include <imm.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "catalog.hpp"
#include "config.hpp"
#include "MinHook.h"

namespace mod {

// Defined in hooks.hpp
void Log(const char* fmt, ...);
ModConfig GetConfigSnapshot();
void ApplyOverlaySelection(
    const std::vector<int32_t>& buff_ids,
    const std::vector<int32_t>& tier_pairs,
    const std::vector<int32_t>& wep_ids);
std::string WideToUtf8(const std::wstring& ws);
std::wstring Utf8ToWide(const std::string& s);

namespace overlay {

// ============================================================
// Embedded HLSL shader (precompiled asynchronously off-thread)
// Modes:
//   0 = solid / vertex-colored gradient quad
//   1 = 2x supersampled serif glyph atlas
//   2 = ethereal drifting moonlight mist (tabs / toasts / buttons)
//   3 = silver-blue luminous focus bezel
//   4 = antialiased rounded rectangle fill
//   5 = antialiased rounded rectangle outline
//   6 = feathered misty Nightreign dialog panel & hover tooltip
// ============================================================
inline constexpr const char* kUiShaderHlsl = R"(
cbuffer UiCB : register(b0) {
    float4 ScreenAndHdr; // xy = 2/W, 2/H; z = hdr_gain (1.0 SDR, >1.0 scRGB); w = is_scrgb
    float4 TimeAndPad;   // x = time_sec
};

Texture2D<float> AtlasTex   : register(t0);
Texture2D<float4> CursorTex : register(t1);
SamplerState LinearClamp    : register(s0);

struct VSIn {
    float2 pos   : POSITION;
    float2 uv    : TEXCOORD0;
    float4 col   : COLOR0;
    float  mode  : TEXCOORD1;
    float2 extra : TEXCOORD2;
};

struct PSIn {
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float4 col   : COLOR0;
    float  mode  : TEXCOORD1;
    float2 extra : TEXCOORD2;
};

PSIn VSMain(VSIn v) {
    PSIn o;
    float nx = v.pos.x * ScreenAndHdr.x - 1.0f;
    float ny = 1.0f - v.pos.y * ScreenAndHdr.y;
    o.pos = float4(nx, ny, 0.0f, 1.0f);
    o.uv = v.uv;
    o.col = v.col;
    o.mode = v.mode;
    o.extra = v.extra;
    return o;
}

float Hash21(float2 p) {
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float Noise2D(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    float a = Hash21(i);
    float b = Hash21(i + float2(1.0f, 0.0f));
    float c = Hash21(i + float2(0.0f, 1.0f));
    float d = Hash21(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float SdRoundBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0f) + length(max(q, 0.0f)) - r;
}

float3 SrgbToLinear(float3 c) {
    return pow(max(c, 0.0f), 2.2f);
}

float4 PSMain(PSIn p) : SV_TARGET {
    float4 col = p.col;
    float m = p.mode;

    if (m < 0.5f) {
        // Mode 0: Solid / vertex-colored gradient quad
    } else if (m < 1.5f) {
        // Mode 1: Glyph atlas coverage
        float cov = AtlasTex.Sample(LinearClamp, p.uv);
        col.a *= cov;
    } else if (m < 2.5f) {
        // Mode 2: Ethereal drifting moonlight mist
        float t = TimeAndPad.x;
        float2 q = p.uv;
        if (p.extra.y > 0.5f) {
            float dx = q.x;
            float dy = (1.0f - q.y) * 0.50f;
            float r2 = dx * dx * 1.25f + dy * dy * 2.5f;
            float falloff = exp(-r2 * 2.5f) * smoothstep(1.0f, 0.72f, abs(q.x)) * smoothstep(-1.0f, -0.35f, q.y);
            float lineCore = exp(-dy * 15.0f) * exp(-dx * dx * 2.2f);
            float n1 = Noise2D(float2(q.x * 2.6f - t * 0.20f + p.extra.x, q.y * 2.0f + t * 0.07f));
            float n2 = Noise2D(float2(q.x * 5.2f + t * 0.14f + p.extra.x * 1.7f, q.y * 3.8f));
            float wisp = 0.74f + 0.40f * (n1 * 0.65f + n2 * 0.35f);
            float alpha = saturate(falloff * wisp + lineCore * 0.88f);
            col.rgb = lerp(col.rgb, float3(0.93f, 0.96f, 1.0f), saturate(lineCore * 0.9f));
            col.a *= alpha;
        } else {
            float r2 = dot(q, q);
            float falloff = exp(-r2 * 2.5f) * smoothstep(1.0f, 0.52f, length(q));
            float n1 = Noise2D(float2(q.x * 2.4f - t * 0.22f + p.extra.x, q.y * 2.0f + p.extra.x * 0.5f));
            float n2 = Noise2D(float2(q.x * 4.6f + t * 0.13f, q.y * 3.6f - t * 0.08f));
            float wisp = 0.70f + 0.46f * (n1 * 0.65f + n2 * 0.35f);
            col.a *= saturate(falloff * wisp);
        }
    } else if (m < 3.5f) {
        // Mode 3: Silver-blue luminous focus bezel
        float d = SdRoundBox(p.uv, p.extra, 1.5f);
        float fill = (d < 0.0f) ? (0.12f + 0.20f * exp(d * 0.24f)) : 0.0f;
        float rim = smoothstep(1.55f, 0.35f, abs(d));
        float outerGlow = (d > 0.0f) ? (0.48f * exp(-d * 0.24f)) : 0.0f;
        float a = saturate(max(rim * 0.92f, max(fill, outerGlow)));
        float3 rimCol = float3(0.92f, 0.95f, 1.0f);
        col.rgb = lerp(col.rgb, rimCol, saturate(rim * 0.88f));
        col.a *= a;
    } else if (m < 4.5f) {
        // Mode 4: Smooth antialiased rounded rectangle fill
        float rad = min(4.5f, min(p.extra.x, p.extra.y));
        float d = SdRoundBox(p.uv, p.extra, rad);
        col.a *= smoothstep(0.75f, -0.75f, d);
    } else if (m < 5.5f) {
        // Mode 5: Smooth antialiased rounded rectangle outline
        float rad = min(4.5f, min(p.extra.x, p.extra.y));
        float d = SdRoundBox(p.uv, p.extra, rad);
        col.a *= smoothstep(1.35f, 0.25f, abs(d));
    } else if (m < 6.5f) {
        // Mode 6: Feathered misty Nightreign dialog frame (ETERNAL_DIALOG + drifting mist look)
        // uv = pixel offset from center; extra.xy = inner box half-size (hw, hh)
        // col.rgb = mist/border tint, col.a = master alpha
        float t = TimeAndPad.x;
        float d = SdRoundBox(p.uv, p.extra, 10.0f);

        // Two-octave slowly drifting ethereal mist field
        float2 np = p.uv * 0.0085f;
        float n1 = Noise2D(np + float2(-t * 0.11f, t * 0.03f));
        float n2 = Noise2D(np * 2.15f + float2(t * 0.07f, -t * 0.05f));
        float fog = 0.68f + 0.56f * (n1 * 0.62f + n2 * 0.38f);

        // Deep midnight-indigo slate interior with subtle top twilight wash & soft edge bloom
        float topWash = saturate(1.0f - (p.uv.y + p.extra.y) / max(1.0f, p.extra.y * 0.72f));
        float3 slate = float3(0.035f, 0.039f, 0.082f) + float3(0.022f, 0.024f, 0.056f) * topWash;
        float innerEdge = exp(-max(0.0f, -d) * 0.048f);
        float3 inCol = lerp(slate, p.col.rgb * 0.52f, innerEdge * 0.42f * fog);

        // Soft feathered misty perimeter & smoky outer halo
        float halo = exp(-max(0.0f, d) * 0.078f) * smoothstep(42.0f, 3.0f, d);
        float rimGlow = exp(-abs(d) * 0.19f) * 0.42f;
        float3 mistCol = lerp(p.col.rgb * 0.42f, p.col.rgb * 0.86f, saturate(rimGlow * 1.8f));

        float insideMask = smoothstep(3.5f, -3.5f, d);
        float coreAlpha = 0.925f;
        float outAlpha = saturate((halo * 0.62f + rimGlow * 0.55f) * fog);

        float3 finalRgb = lerp(mistCol, inCol + p.col.rgb * (rimGlow * 0.28f * fog), insideMask);
        float finalA = lerp(outAlpha, saturate(coreAlpha + rimGlow * 0.07f), insideMask);
        col = float4(finalRgb, finalA * p.col.a);
    } else {
        // Mode 7: Native host game cursor sprite (RGBA8 loaded at runtime from PE resources)
        float4 tex = CursorTex.Sample(LinearClamp, p.uv);
        col = float4(tex.rgb, tex.a * p.col.a);
    }

    if (ScreenAndHdr.w > 0.5f) {
        col.rgb = SrgbToLinear(col.rgb) * ScreenAndHdr.z;
    }
    return col;
}
)";

// ============================================================
// Background-Compiled HLSL Bytecode Cache
// ============================================================
inline std::mutex g_shader_cache_mtx;
inline ID3DBlob*  g_cached_vs_blob = nullptr;
inline ID3DBlob*  g_cached_ps_blob = nullptr;

inline bool CompileUiShaders(ID3DBlob** out_vs, ID3DBlob** out_ps) {
    {
        std::lock_guard<std::mutex> lock(g_shader_cache_mtx);
        if (g_cached_vs_blob && g_cached_ps_blob) {
            g_cached_vs_blob->AddRef();
            g_cached_ps_blob->AddRef();
            *out_vs = g_cached_vs_blob;
            *out_ps = g_cached_ps_blob;
            return true;
        }
    }

    HMODULE hcomp = GetModuleHandleW(L"d3dcompiler_47.dll");
    if (!hcomp) hcomp = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!hcomp) {
        Log("[Overlay:DX12] Failed to load d3dcompiler_47.dll");
        return false;
    }
    auto fnCompile = reinterpret_cast<pD3DCompile>(GetProcAddress(hcomp, "D3DCompile"));
    if (!fnCompile) return false;

    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    ID3DBlob* err_blob = nullptr;

    HRESULT hr = fnCompile(kUiShaderHlsl, std::strlen(kUiShaderHlsl), "ui.hlsl", nullptr, nullptr,
                           "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs_blob, &err_blob);
    if (FAILED(hr)) {
        if (err_blob) {
            Log("[Overlay:DX12] VS compile error: %s", static_cast<const char*>(err_blob->GetBufferPointer()));
            err_blob->Release();
        }
        return false;
    }
    if (err_blob) { err_blob->Release(); err_blob = nullptr; }

    hr = fnCompile(kUiShaderHlsl, std::strlen(kUiShaderHlsl), "ui.hlsl", nullptr, nullptr,
                   "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps_blob, &err_blob);
    if (FAILED(hr)) {
        if (err_blob) {
            Log("[Overlay:DX12] PS compile error: %s", static_cast<const char*>(err_blob->GetBufferPointer()));
            err_blob->Release();
        }
        vs_blob->Release();
        return false;
    }
    if (err_blob) { err_blob->Release(); err_blob = nullptr; }

    {
        std::lock_guard<std::mutex> lock(g_shader_cache_mtx);
        if (!g_cached_vs_blob) { g_cached_vs_blob = vs_blob; g_cached_vs_blob->AddRef(); }
        if (!g_cached_ps_blob) { g_cached_ps_blob = ps_blob; g_cached_ps_blob->AddRef(); }
    }

    *out_vs = vs_blob;
    *out_ps = ps_blob;
    return true;
}

inline void PrecompileShadersOnBackground() {
    LARGE_INTEGER t0{}, t1{}, freq{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    ID3DBlob* vs = nullptr;
    ID3DBlob* ps = nullptr;
    if (CompileUiShaders(&vs, &ps)) {
        if (vs) vs->Release();
        if (ps) ps->Release();
        QueryPerformanceCounter(&t1);
        double ms = freq.QuadPart > 0
            ? (static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart))
            : 0.0;
        Log("[Overlay:DX12] Precompiled HLSL shaders on background thread in %.1f ms.", ms);
    }
}

inline void ReleaseCachedShaders() {
    std::lock_guard<std::mutex> lock(g_shader_cache_mtx);
    if (g_cached_vs_blob) { g_cached_vs_blob->Release(); g_cached_vs_blob = nullptr; }
    if (g_cached_ps_blob) { g_cached_ps_blob->Release(); g_cached_ps_blob = nullptr; }
}

// ============================================================
// Geometry, Color & Animation Primitives
// ============================================================
struct UiVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
    float mode;
    float ex, ey;
};

struct Color {
    float r, g, b, a;
};

constexpr Color RgbCol(int r, int g, int b, float a = 1.0f) {
    return { r / 255.0f, g / 255.0f, b / 255.0f, a };
}

constexpr Color WithAlpha(Color c, float a) {
    return { c.r, c.g, c.b, c.a * a };
}

inline Color LerpCol(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    };
}

inline float EaseOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

// Nightreign ethereal palette (bone-white, pale-gold, twilight-indigo & misty-violet)
inline constexpr Color CLR_BACKDROP      = RgbCol(2,   3,   10,  0.46f);
inline constexpr Color CLR_MIST_FRAME    = RgbCol(156, 162, 224, 1.00f);
inline constexpr Color CLR_TIP_MIST      = RgbCol(164, 170, 232, 1.00f);
inline constexpr Color CLR_FRAME_INNER   = RgbCol(180, 186, 228, 0.16f);
inline constexpr Color CLR_HAIR          = RgbCol(204, 200, 236, 0.34f);
inline constexpr Color CLR_TEXT          = RgbCol(224, 218, 204, 1.00f);
inline constexpr Color CLR_TEXT_BRIGHT   = RgbCol(246, 242, 232, 1.00f);
inline constexpr Color CLR_TEXT_SOFT     = RgbCol(210, 206, 222, 0.94f);
inline constexpr Color CLR_DIM           = RgbCol(148, 145, 138, 1.00f);
inline constexpr Color CLR_GOLD          = RgbCol(214, 192, 136, 1.00f);
inline constexpr Color CLR_GOLD_BRIGHT   = RgbCol(246, 218, 142, 1.00f);
inline constexpr Color CLR_MOON_MIST     = RgbCol(138, 168, 242, 1.00f);
inline constexpr Color CLR_VIOLET_MIST   = RgbCol(156, 142, 232, 1.00f);
inline constexpr Color CLR_DIAMOND_IDLE  = RgbCol(136, 134, 168, 0.65f);
inline constexpr Color CLR_DIAMOND_HOV   = RgbCol(176, 152, 244, 0.95f);
inline constexpr Color CLR_CELL_HOV_L    = RgbCol(118, 114, 204, 0.30f);
inline constexpr Color CLR_CELL_HOV_R    = RgbCol(64,  68,  132, 0.04f);
inline constexpr Color CLR_CELL_SEL_L    = RgbCol(176, 146, 84,  0.17f);
inline constexpr Color CLR_CELL_SEL_R    = RgbCol(96,  80,  46,  0.02f);
inline constexpr Color CLR_INPUT_BG      = RgbCol(5,   6,   16,  0.64f);
inline constexpr Color CLR_KEYCAP_BG     = RgbCol(14,  15,  28,  0.90f);
inline constexpr Color CLR_KEYCAP_BORDER = RgbCol(228, 222, 206, 0.50f);
inline constexpr Color CLR_BTN_BG        = RgbCol(20,  23,  44,  0.72f);
inline constexpr Color CLR_BTN_BG_HOV    = RgbCol(38,  42,  78,  0.90f);
inline constexpr Color CLR_BTN_BORDER    = RgbCol(168, 178, 218, 0.32f);
inline constexpr Color CLR_BTN_BORDER_H  = RgbCol(224, 212, 178, 0.72f);
inline constexpr Color CLR_DANGER        = RgbCol(220, 130, 114, 1.00f);
inline constexpr Color CLR_DANGER_BG     = RgbCol(64,  24,  26,  0.88f);

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

// Forward-declared live backbuffer dims so background prewarm matches exact screen scale
inline std::atomic<uint32_t> g_bb_width{0};
inline std::atomic<uint32_t> g_bb_height{0};

inline float ComputeUiScale(float sw, float sh) {
    return std::clamp(std::min(sw / 1920.0f, sh / 1080.0f), 0.70f, 1.90f);
}

// ============================================================
// 2x Supersampled Serif CJK Glyph Atlas (2048x2048 R8_UNORM)
// Uses positive cell height matching vanilla Nightreign / Noto Serif SC Regular.
// ============================================================
struct GlyphInfo {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float w = 0, h = 0;
    float advance = 0;
    float x_offset = 0;
    float y_offset = 0;
};

class FontAtlas {
public:
    static constexpr int ATLAS_W = 2048;
    static constexpr int ATLAS_H = 2048;
    static constexpr int NUM_SLOTS = 4; // 0: body (25px cell), 1: keycap (17.5px), 2: small (21.5px), 3: tab/title (30.5px semibold)

    FontAtlas() = default;
    FontAtlas(const FontAtlas&) = delete;
    FontAtlas& operator=(const FontAtlas&) = delete;
    FontAtlas(FontAtlas&& other) noexcept { *this = std::move(other); }
    FontAtlas& operator=(FontAtlas&& other) noexcept {
        if (this == &other) return *this;
        Shutdown();
        m_initialized = other.m_initialized; other.m_initialized = false;
        m_scale = other.m_scale;
        m_hdc = other.m_hdc; other.m_hdc = nullptr;
        m_dib = other.m_dib; other.m_dib = nullptr;
        m_old_bmp = other.m_old_bmp; other.m_old_bmp = nullptr;
        m_dib_bits = other.m_dib_bits; other.m_dib_bits = nullptr;
        for (int i = 0; i < NUM_SLOTS; ++i) {
            m_fonts[i] = other.m_fonts[i]; other.m_fonts[i] = nullptr;
            m_font_px[i] = other.m_font_px[i];
            m_line_h[i] = other.m_line_h[i];
        }
        m_body_face = std::move(other.m_body_face);
        m_bold_face = std::move(other.m_bold_face);
        m_body_weight = other.m_body_weight;
        m_bold_weight = other.m_bold_weight;
        m_pixels = std::move(other.m_pixels);
        m_glyphs = std::move(other.m_glyphs);
        m_pen_x = other.m_pen_x;
        m_pen_y = other.m_pen_y;
        m_row_h = other.m_row_h;
        m_dirty = other.m_dirty;
        return *this;
    }
    ~FontAtlas() { Shutdown(); }

    void Init(float ui_scale) {
        if (m_initialized && std::fabs(ui_scale - m_scale) < 0.04f) {
            EnsureGdiHandles();
            return;
        }
        Shutdown();

        m_scale = std::clamp(ui_scale, 0.70f, 2.25f);
        m_pixels.assign(static_cast<size_t>(ATLAS_W) * ATLAS_H, 0);
        m_glyphs.clear();
        m_pen_x = 2;
        m_pen_y = 2;
        m_row_h = 0;
        m_dirty = true;

        InitGdiHandles();
        m_initialized = true;
    }

    void DetachGdiHandles() {
        if (m_hdc) {
            if (m_old_bmp) SelectObject(m_hdc, m_old_bmp);
            m_old_bmp = nullptr;
            if (m_dib) DeleteObject(m_dib);
            m_dib = nullptr;
            m_dib_bits = nullptr;
            for (int i = 0; i < NUM_SLOTS; ++i) {
                if (m_fonts[i]) { DeleteObject(m_fonts[i]); m_fonts[i] = nullptr; }
            }
            DeleteDC(m_hdc);
            m_hdc = nullptr;
        }
    }

    bool AdoptPrewarmed(FontAtlas& src, float target_scale) {
        if (!src.m_initialized || std::fabs(src.m_scale - target_scale) >= 0.04f) return false;
        Shutdown();
        m_scale = src.m_scale;
        m_pixels = std::move(src.m_pixels);
        m_glyphs = std::move(src.m_glyphs);
        m_pen_x = src.m_pen_x;
        m_pen_y = src.m_pen_y;
        m_row_h = src.m_row_h;
        for (int i = 0; i < NUM_SLOTS; ++i) {
            m_font_px[i] = src.m_font_px[i];
            m_line_h[i] = src.m_line_h[i];
        }
        m_body_face = src.m_body_face;
        m_bold_face = src.m_bold_face;
        m_body_weight = src.m_body_weight;
        m_bold_weight = src.m_bold_weight;
        m_dirty = true;
        m_initialized = true;
        src.m_initialized = false;
        InitGdiHandles();
        return true;
    }

    void Shutdown() {
        DetachGdiHandles();
        m_initialized = false;
    }

    float LineHeight(int slot) const {
        if (slot < 0 || slot >= NUM_SLOTS) slot = 0;
        return m_line_h[slot];
    }

    const GlyphInfo& GetGlyph(uint32_t cp, int slot) {
        if (slot < 0 || slot >= NUM_SLOTS) slot = 0;
        uint64_t key = (static_cast<uint64_t>(slot) << 32) | cp;
        auto it = m_glyphs.find(key);
        if (it != m_glyphs.end()) return it->second;
        EnsureGdiHandles();
        return RasterizeGlyph(cp, slot, key);
    }

    void PrewarmW(const std::wstring& ws, int slot) {
        for (wchar_t ch : ws) {
            if (ch > 0x20) GetGlyph(static_cast<uint32_t>(ch), slot);
        }
    }

    void PrewarmUtf8(const std::string& utf8, int slot) {
        if (!utf8.empty()) PrewarmW(Utf8ToWide(utf8), slot);
    }

    float MeasureTextW(const std::wstring& ws, int slot) {
        float w = 0.0f;
        for (wchar_t ch : ws) {
            if (ch == L'\r' || ch == L'\n') continue;
            w += GetGlyph(static_cast<uint32_t>(ch), slot).advance;
        }
        return w;
    }

    // CJK-aware word wrap (preserves ASCII numbers/tokens & avoids closing punctuation at line start)
    std::vector<std::wstring> WrapLinesW(const std::wstring& ws, int slot, float max_w) {
        std::vector<std::wstring> lines;
        if (ws.empty() || max_w <= 20.0f) {
            if (!ws.empty()) lines.push_back(ws);
            return lines;
        }

        auto is_closing_punct = [](wchar_t c) -> bool {
            switch (c) {
                case L'\uFF0C': case L'\u3002': case L'\u3001': case L'\uFF1B': case L'\uFF1A':
                case L'\uFF01': case L'\uFF1F': case L'\u300D': case L'\u300F': case L'\uFF09':
                case L')':      case L']':      case L'%':      case L',':      case L'.':
                case L';':      case L':':      case L'!':      case L'?':      case L'\u2026':
                case L'\u00B7':
                    return true;
                default:
                    return false;
            }
        };

        std::wstring cur;
        float cur_w = 0.0f;
        bool wrapped = false;
        size_t i = 0;
        const size_t n = ws.size();

        while (i < n) {
            wchar_t ch = ws[i];
            if (ch == L'\r') { ++i; continue; }
            if (ch == L'\n') {
                lines.push_back(cur);
                cur.clear();
                cur_w = 0.0f;
                wrapped = false;
                ++i;
                continue;
            }
            if (ch == L' ' && cur.empty() && wrapped) {
                ++i;
                continue;
            }

            // Keep contiguous non-space ASCII runs (e.g. "+15%", "120") together
            size_t tok_end = i + 1;
            if (ch < 0x80 && ch != L' ') {
                while (tok_end < n && ws[tok_end] < 0x80 && ws[tok_end] != L' ' && ws[tok_end] != L'\n' && ws[tok_end] != L'\r') {
                    ++tok_end;
                }
            }

            float tok_w = 0.0f;
            for (size_t k = i; k < tok_end; ++k) {
                tok_w += GetGlyph(static_cast<uint32_t>(ws[k]), slot).advance;
            }

            bool closing = (tok_end == i + 1) && is_closing_punct(ch);
            if (cur_w + tok_w > max_w && !cur.empty() && !closing) {
                lines.push_back(cur);
                cur.clear();
                cur_w = 0.0f;
                wrapped = true;
                if (ch == L' ') { i = tok_end; continue; }
            }

            cur.append(ws, i, tok_end - i);
            cur_w += tok_w;
            i = tok_end;
        }
        if (!cur.empty()) lines.push_back(cur);
        return lines;
    }

    bool IsDirty() const { return m_dirty; }
    void ClearDirty() { m_dirty = false; }
    const uint8_t* Data() const { return m_pixels.data(); }
    size_t GlyphCount() const { return m_glyphs.size(); }

private:
    static constexpr int kScratchSize = 180;

    struct FontSpec {
        const wchar_t* face;
        int weight;
    };

    static FontSpec PickFirstAvailable(HDC hdc, const FontSpec* list, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            HFONT f = CreateFontW(40, 0, 0, 0, list[i].weight, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
                                  ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_ROMAN, list[i].face);
            if (!f) continue;
            HGDIOBJ old = SelectObject(hdc, f);
            wchar_t actual[64]{};
            GetTextFaceW(hdc, 64, actual);
            SelectObject(hdc, old);
            DeleteObject(f);
            if (_wcsicmp(actual, list[i].face) == 0) {
                return list[i];
            }
        }
        return {L"SimSun", FW_NORMAL};
    }

    void EnsureGdiHandles() {
        if (!m_hdc && m_initialized) InitGdiHandles();
    }

    void InitGdiHandles() {
        if (m_hdc) return;
        m_hdc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = kScratchSize;
        bmi.bmiHeader.biHeight = -kScratchSize;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        m_dib = CreateDIBSection(m_hdc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&m_dib_bits), nullptr, 0);
        m_old_bmp = SelectObject(m_hdc, m_dib);
        SetBkMode(m_hdc, OPAQUE);
        SetBkColor(m_hdc, RGB(0, 0, 0));
        SetTextColor(m_hdc, RGB(255, 255, 255));

        if (m_body_face.empty()) {
            // Exact match to vanilla Nightreign Simplified Chinese Songti (Noto Serif SC Regular / SemiBold)
            static constexpr FontSpec kBodyCands[] = {
                {L"Noto Serif SC Regular",       FW_NORMAL},
                {L"Source Han Serif SC Regular", FW_NORMAL},
                {L"Noto Serif SC",               FW_NORMAL},
                {L"STSong",                      FW_NORMAL},
                {L"SimSun",                      FW_NORMAL},
                {L"Microsoft YaHei UI",          FW_NORMAL},
            };
            static constexpr FontSpec kBoldCands[] = {
                {L"Noto Serif SC SemiBold",       FW_NORMAL},
                {L"Source Han Serif SC SemiBold", FW_NORMAL},
                {L"Noto Serif SC",                FW_SEMIBOLD},
                {L"STZhongsong",                  FW_NORMAL},
                {L"STSong",                       FW_SEMIBOLD},
                {L"SimSun",                       FW_SEMIBOLD},
                {L"Microsoft YaHei UI",           FW_SEMIBOLD},
            };
            FontSpec bf = PickFirstAvailable(m_hdc, kBodyCands, sizeof(kBodyCands) / sizeof(kBodyCands[0]));
            FontSpec sf = PickFirstAvailable(m_hdc, kBoldCands, sizeof(kBoldCands) / sizeof(kBoldCands[0]));
            m_body_face = bf.face;
            m_body_weight = bf.weight;
            m_bold_face = sf.face;
            m_bold_weight = sf.weight;
            Log("[Overlay:Font] Selected serif faces: body='%s' bold='%s' (scale=%.2f).",
                WideToUtf8(m_body_face).c_str(), WideToUtf8(m_bold_face).c_str(), m_scale);
        }

        // Positive lfHeight = cell height (exact parity with 1920x1080 virtual canvas 20px/26px Songti)
        int sizes[NUM_SLOTS] = {
            std::max(18, static_cast<int>(std::lround(25.0f * m_scale))), // 0: body (grid items, buttons, tooltip body)
            std::max(13, static_cast<int>(std::lround(17.5f * m_scale))), // 1: keycap badges
            std::max(16, static_cast<int>(std::lround(21.5f * m_scale))), // 2: small captions / counts / values
            std::max(22, static_cast<int>(std::lround(30.5f * m_scale)))  // 3: top tabs & tooltip titles (SemiBold)
        };
        const wchar_t* faces[NUM_SLOTS] = {
            m_body_face.c_str(), m_bold_face.c_str(), m_body_face.c_str(), m_bold_face.c_str()
        };
        int weights[NUM_SLOTS] = {
            m_body_weight, m_bold_weight, m_body_weight, m_bold_weight
        };

        for (int i = 0; i < NUM_SLOTS; ++i) {
            m_font_px[i] = sizes[i];
            m_fonts[i] = CreateFontW(
                +(sizes[i] * 2), 0, 0, 0, weights[i], FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_ROMAN, faces[i]);
            if (!m_fonts[i]) {
                m_fonts[i] = CreateFontW(
                    +(sizes[i] * 2), 0, 0, 0, weights[i], FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
            }
            SelectObject(m_hdc, m_fonts[i]);
            TEXTMETRICW tm{};
            GetTextMetricsW(m_hdc, &tm);
            m_line_h[i] = static_cast<float>(tm.tmHeight) * 0.5f;
        }
    }

    const GlyphInfo& RasterizeGlyph(uint32_t cp, int slot, uint64_t key) {
        GlyphInfo info{};
        if (!m_initialized || !m_hdc || !m_dib_bits) {
            return m_glyphs.emplace(key, info).first->second;
        }

        wchar_t wc = static_cast<wchar_t>(cp <= 0xFFFF ? cp : L'?');
        SelectObject(m_hdc, m_fonts[slot]);

        SIZE sz{};
        GetTextExtentPoint32W(m_hdc, &wc, 1, &sz);
        info.advance = static_cast<float>(sz.cx) * 0.5f;

        if (wc == L' ' || wc == 0x3000 || sz.cx <= 0 || sz.cy <= 0) {
            return m_glyphs.emplace(key, info).first->second;
        }

        constexpr int pad_x = 6;
        constexpr int pad_y = 4;
        int draw_w = std::min<int>(kScratchSize - 2, sz.cx + pad_x * 2 + 10);
        int draw_h = std::min<int>(kScratchSize - 2, sz.cy + pad_y * 2 + 8);
        for (int y = 0; y < draw_h; ++y) {
            std::memset(m_dib_bits + y * kScratchSize, 0, static_cast<size_t>(draw_w) * 4);
        }

        TextOutW(m_hdc, pad_x, pad_y, &wc, 1);

        int min_x = draw_w, min_y = draw_h, max_x = -1, max_y = -1;
        for (int y = 0; y < draw_h; ++y) {
            const uint32_t* row = m_dib_bits + y * kScratchSize;
            for (int x = 0; x < draw_w; ++x) {
                uint32_t px = row[x];
                uint8_t v = static_cast<uint8_t>(std::max({(px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF}));
                if (v > 3) {
                    if (x < min_x) min_x = x;
                    if (x > max_x) max_x = x;
                    if (y < min_y) min_y = y;
                    if (y > max_y) max_y = y;
                }
            }
        }

        if (max_x < min_x || max_y < min_y) {
            return m_glyphs.emplace(key, info).first->second;
        }

        min_x = std::max(0, min_x & ~1);
        min_y = std::max(0, min_y & ~1);
        max_x = std::min(draw_w - 1, (max_x | 1));
        max_y = std::min(draw_h - 1, (max_y | 1));

        int gw = (max_x - min_x + 1) / 2;
        int gh = (max_y - min_y + 1) / 2;
        if (gw <= 0 || gh <= 0) {
            return m_glyphs.emplace(key, info).first->second;
        }

        if (m_pen_x + gw + 2 >= ATLAS_W) {
            m_pen_x = 2;
            m_pen_y += m_row_h + 2;
            m_row_h = 0;
        }
        if (m_pen_y + gh + 2 >= ATLAS_H) {
            return m_glyphs.emplace(key, info).first->second;
        }

        for (int y = 0; y < gh; ++y) {
            const uint32_t* s0 = m_dib_bits + (min_y + y * 2) * kScratchSize + min_x;
            const uint32_t* s1 = m_dib_bits + (min_y + y * 2 + 1) * kScratchSize + min_x;
            uint8_t* dst = m_pixels.data() + static_cast<size_t>(m_pen_y + y) * ATLAS_W + m_pen_x;
            for (int x = 0; x < gw; ++x) {
                auto lum = [](uint32_t px) -> uint32_t {
                    return (((px >> 16) & 0xFF) * 3 + ((px >> 8) & 0xFF) * 6 + (px & 0xFF)) / 10;
                };
                uint32_t sum = lum(s0[x * 2]) + lum(s0[x * 2 + 1]) + lum(s1[x * 2]) + lum(s1[x * 2 + 1]);
                float avg = std::clamp(static_cast<float>(sum) / (4.0f * 255.0f), 0.0f, 1.0f);
                // Clean neutral coverage (preserves delicate Songti horizontal/vertical stroke contrast)
                dst[x] = static_cast<uint8_t>(std::lround(avg * 255.0f));
            }
        }

        info.u0 = static_cast<float>(m_pen_x) / static_cast<float>(ATLAS_W);
        info.v0 = static_cast<float>(m_pen_y) / static_cast<float>(ATLAS_H);
        info.u1 = static_cast<float>(m_pen_x + gw) / static_cast<float>(ATLAS_W);
        info.v1 = static_cast<float>(m_pen_y + gh) / static_cast<float>(ATLAS_H);
        info.w = static_cast<float>(gw);
        info.h = static_cast<float>(gh);
        info.x_offset = static_cast<float>(min_x - pad_x) * 0.5f;
        info.y_offset = static_cast<float>(min_y - pad_y) * 0.5f;

        m_pen_x += gw + 2;
        if (gh > m_row_h) m_row_h = gh;
        m_dirty = true;

        return m_glyphs.emplace(key, info).first->second;
    }

    bool m_initialized = false;
    float m_scale = 1.0f;
    HDC m_hdc = nullptr;
    HBITMAP m_dib = nullptr;
    HGDIOBJ m_old_bmp = nullptr;
    uint32_t* m_dib_bits = nullptr;
    HFONT m_fonts[NUM_SLOTS]{};
    int m_font_px[NUM_SLOTS]{};
    float m_line_h[NUM_SLOTS]{};
    std::wstring m_body_face;
    std::wstring m_bold_face;
    int m_body_weight = FW_NORMAL;
    int m_bold_weight = FW_SEMIBOLD;

    std::vector<uint8_t> m_pixels;
    std::unordered_map<uint64_t, GlyphInfo> m_glyphs;
    int m_pen_x = 2;
    int m_pen_y = 2;
    int m_row_h = 0;
    bool m_dirty = false;
};

// Off-thread prewarmed FontAtlas handoff
inline std::mutex g_prewarm_atlas_mtx;
inline FontAtlas  g_prewarm_atlas;
inline std::atomic<bool> g_prewarm_atlas_ready{false};

inline void PrewarmFontAtlasOnBackground(const catalog::LiveCatalog& cat) {
    LARGE_INTEGER t0{}, t1{}, freq{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    uint32_t bw = g_bb_width.load(std::memory_order_relaxed);
    uint32_t bh = g_bb_height.load(std::memory_order_relaxed);
    float sw = (bw > 320) ? static_cast<float>(bw) : static_cast<float>(GetSystemMetrics(SM_CXSCREEN));
    float sh = (bh > 200) ? static_cast<float>(bh) : static_cast<float>(GetSystemMetrics(SM_CYSCREEN));
    if (sw < 640.0f || sh < 480.0f) { sw = 1920.0f; sh = 1080.0f; }
    float scale = ComputeUiScale(sw, sh);

    FontAtlas tmp;
    tmp.Init(scale);

    std::wstring ascii = L"0123456789+-/%.,:()[]ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    tmp.PrewarmW(ascii, 0);
    tmp.PrewarmW(L"ZCXFQBYDelLB RBEsc", 1);
    tmp.PrewarmW(ascii, 2);
    tmp.PrewarmW(L"\u6B66\u5668\u8BCD\u6761\u6F5C\u5728\u80FD\u529B", 3); // 武器词条潜在能力
    tmp.PrewarmW(L"\u5DF2\u9009\u672A\u9009\u542F\u7528\u5173\u95ED\u6570\u503C\uFF1A\u2014\u4FDD\u5B58\u5168", 2);
    tmp.PrewarmW(L"\u641C\u7D22\u8BCD\u6761\u540D\u79F0\u6216\u8BF4\u660E\u4EC5\u770B\u5DF2\u9009\u5168\u9009\u6E05\u7A7A\u9009\u62E9\u786E\u8BA4\u5DF2\u5B9E\u65F6\u751F\u6548\u5E76\u4FDD\u5B58\u6CA1\u6709\u5339\u914D\u7684\u8BCD\u6761\u6682\u65E0\u8BE6\u7EC6\u8BF4\u660E\u2026?", 0);

    for (const auto& g : cat.weapon_groups) {
        tmp.PrewarmUtf8(g.group_name, 0);
        tmp.PrewarmUtf8(g.group_name, 3);
        tmp.PrewarmUtf8(g.display_values, 2);
        tmp.PrewarmUtf8(g.info, 0);
    }
    for (const auto& g : cat.buff_groups) {
        tmp.PrewarmUtf8(g.group_name, 0);
        tmp.PrewarmUtf8(g.group_name, 3);
        tmp.PrewarmUtf8(g.display_values, 2);
        tmp.PrewarmUtf8(g.info, 0);
    }

    size_t gcount = tmp.GlyphCount();
    tmp.DetachGdiHandles();

    {
        std::lock_guard<std::mutex> lock(g_prewarm_atlas_mtx);
        g_prewarm_atlas = std::move(tmp);
    }
    g_prewarm_atlas_ready.store(true, std::memory_order_release);

    QueryPerformanceCounter(&t1);
    double ms = freq.QuadPart > 0
        ? (static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart))
        : 0.0;
    Log("[Overlay:Font] Prewarmed %zu serif glyphs on background thread in %.1f ms (scale=%.2f).", gcount, ms, scale);
}

// ============================================================
// UI DrawList Builder (Nightreign-native primitives)
// ============================================================
class DrawList {
public:
    void Clear() { m_verts.clear(); }
    const std::vector<UiVertex>& Vertices() const { return m_verts; }

    void PushTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
        if (c.a <= 0.001f) return;
        m_verts.push_back({x0, y0, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0});
        m_verts.push_back({x1, y1, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0});
        m_verts.push_back({x2, y2, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0});
    }

    void PushQuad4(float x, float y, float w, float h, Color c_tl, Color c_tr, Color c_br, Color c_bl) {
        if (w <= 0.0f || h <= 0.0f) return;
        UiVertex v0{x,     y,     0, 0, c_tl.r, c_tl.g, c_tl.b, c_tl.a, 0.0f, 0, 0};
        UiVertex v1{x + w, y,     0, 0, c_tr.r, c_tr.g, c_tr.b, c_tr.a, 0.0f, 0, 0};
        UiVertex v2{x + w, y + h, 0, 0, c_br.r, c_br.g, c_br.b, c_br.a, 0.0f, 0, 0};
        UiVertex v3{x,     y + h, 0, 0, c_bl.r, c_bl.g, c_bl.b, c_bl.a, 0.0f, 0, 0};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    void PushRect(float x, float y, float w, float h, Color c) {
        if (w <= 0.0f || h <= 0.0f || c.a <= 0.001f) return;
        PushQuad4(x, y, w, h, c, c, c, c);
    }

    void PushBorder(float x, float y, float w, float h, float t, Color c) {
        PushRect(x, y, w, t, c);
        PushRect(x, y + h - t, w, t, c);
        PushRect(x, y + t, t, h - 2.0f * t, c);
        PushRect(x + w - t, y + t, t, h - 2.0f * t, c);
    }

    void PushLine(float x0, float y0, float x1, float y1, float thickness, Color c) {
        if (c.a <= 0.001f) return;
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.001f) return;
        float nx = (-dy / len) * (thickness * 0.5f);
        float ny = ( dx / len) * (thickness * 0.5f);
        UiVertex v0{x0 + nx, y0 + ny, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex v1{x1 + nx, y1 + ny, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex v2{x1 - nx, y1 - ny, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex v3{x0 - nx, y0 - ny, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    void PushDiamond(float cx, float cy, float r, Color c) {
        if (r <= 0.1f || c.a <= 0.001f) return;
        UiVertex vt{cx,     cy - r, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex vr{cx + r, cy,     0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex vb{cx,     cy + r, 0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        UiVertex vl{cx - r, cy,     0, 0, c.r, c.g, c.b, c.a, 0.0f, 0, 0};
        m_verts.push_back(vt); m_verts.push_back(vr); m_verts.push_back(vb);
        m_verts.push_back(vt); m_verts.push_back(vb); m_verts.push_back(vl);
    }

    void PushDiamondOutline(float cx, float cy, float r, float thickness, Color c) {
        if (r <= 0.2f || c.a <= 0.001f) return;
        PushLine(cx, cy - r, cx + r, cy, thickness, c);
        PushLine(cx + r, cy, cx, cy + r, thickness, c);
        PushLine(cx, cy + r, cx - r, cy, thickness, c);
        PushLine(cx - r, cy, cx, cy - r, thickness, c);
    }

    void PushCircleOutline(float cx, float cy, float r, float thickness, Color c, int segs = 20) {
        constexpr float kTwoPi = 6.2831853f;
        for (int i = 0; i < segs; ++i) {
            float a0 = kTwoPi * static_cast<float>(i) / static_cast<float>(segs);
            float a1 = kTwoPi * static_cast<float>(i + 1) / static_cast<float>(segs);
            PushLine(cx + std::cos(a0) * r, cy + std::sin(a0) * r,
                     cx + std::cos(a1) * r, cy + std::sin(a1) * r, thickness, c);
        }
    }

    void PushHair(float x, float y, float w, Color c, float h = 1.2f) {
        if (w <= 2.0f || c.a <= 0.001f) return;
        float m = std::min(96.0f, w * 0.25f);
        Color c0{c.r, c.g, c.b, 0.0f};
        PushQuad4(x, y, m, h, c0, c, c, c0);
        PushRect(x + m, y, w - 2.0f * m, h, c);
        PushQuad4(x + w - m, y, m, h, c, c0, c0, c);
    }

    void PushMist(float x, float y, float w, float h, Color c, float seed, bool tab_anchored = false) {
        if (w <= 0.0f || h <= 0.0f || c.a <= 0.001f) return;
        float anchor = tab_anchored ? 1.0f : 0.0f;
        UiVertex v0{x,     y,     -1.0f, -1.0f, c.r, c.g, c.b, c.a, 2.0f, seed, anchor};
        UiVertex v1{x + w, y,      1.0f, -1.0f, c.r, c.g, c.b, c.a, 2.0f, seed, anchor};
        UiVertex v2{x + w, y + h,  1.0f,  1.0f, c.r, c.g, c.b, c.a, 2.0f, seed, anchor};
        UiVertex v3{x,     y + h, -1.0f,  1.0f, c.r, c.g, c.b, c.a, 2.0f, seed, anchor};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    void PushFocusBezel(float x, float y, float w, float h, Color c, float glow_pad = 10.0f) {
        if (w <= 2.0f || h <= 2.0f || c.a <= 0.001f) return;
        float hw = w * 0.5f;
        float hh = h * 0.5f;
        float ux = hw + glow_pad;
        float uy = hh + glow_pad;
        float x0 = x - glow_pad;
        float y0 = y - glow_pad;
        float x1 = x + w + glow_pad;
        float y1 = y + h + glow_pad;
        UiVertex v0{x0, y0, -ux, -uy, c.r, c.g, c.b, c.a, 3.0f, hw, hh};
        UiVertex v1{x1, y0,  ux, -uy, c.r, c.g, c.b, c.a, 3.0f, hw, hh};
        UiVertex v2{x1, y1,  ux,  uy, c.r, c.g, c.b, c.a, 3.0f, hw, hh};
        UiVertex v3{x0, y1, -ux,  uy, c.r, c.g, c.b, c.a, 3.0f, hw, hh};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    void PushRoundRectFilled(float x, float y, float w, float h, Color c) {
        if (w <= 1.0f || h <= 1.0f || c.a <= 0.001f) return;
        float hw = w * 0.5f;
        float hh = h * 0.5f;
        float pad = 1.5f;
        UiVertex v0{x - pad,     y - pad,     -(hw + pad), -(hh + pad), c.r, c.g, c.b, c.a, 4.0f, hw, hh};
        UiVertex v1{x + w + pad, y - pad,      (hw + pad), -(hh + pad), c.r, c.g, c.b, c.a, 4.0f, hw, hh};
        UiVertex v2{x + w + pad, y + h + pad,  (hw + pad),  (hh + pad), c.r, c.g, c.b, c.a, 4.0f, hw, hh};
        UiVertex v3{x - pad,     y + h + pad, -(hw + pad),  (hh + pad), c.r, c.g, c.b, c.a, 4.0f, hw, hh};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    void PushRoundRectBorder(float x, float y, float w, float h, Color c) {
        if (w <= 1.0f || h <= 1.0f || c.a <= 0.001f) return;
        float hw = w * 0.5f;
        float hh = h * 0.5f;
        float pad = 2.0f;
        UiVertex v0{x - pad,     y - pad,     -(hw + pad), -(hh + pad), c.r, c.g, c.b, c.a, 5.0f, hw, hh};
        UiVertex v1{x + w + pad, y - pad,      (hw + pad), -(hh + pad), c.r, c.g, c.b, c.a, 5.0f, hw, hh};
        UiVertex v2{x + w + pad, y + h + pad,  (hw + pad),  (hh + pad), c.r, c.g, c.b, c.a, 5.0f, hw, hh};
        UiVertex v3{x - pad,     y + h + pad, -(hw + pad),  (hh + pad), c.r, c.g, c.b, c.a, 5.0f, hw, hh};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    // Feathered misty Nightreign dialog frame (modeled after soft-edged Nightreign shadow dialogs)
    void PushMistyDialogFrame(float x, float y, float w, float h, float s, Color mist_tint, float alpha, float halo_px = 38.0f) {
        if (w <= 4.0f || h <= 4.0f || alpha <= 0.005f) return;
        // Soft ambient drop shadow beneath the misty halo
        for (int i = 3; i >= 1; --i) {
            float o = (10.0f * static_cast<float>(i) + halo_px * 0.45f) * s;
            PushRect(x - o, y - o + 6.0f * s, w + 2.0f * o, h + 2.0f * o, RgbCol(0, 0, 6, 0.06f * alpha));
        }
        float halo = halo_px * s;
        float hw = w * 0.5f;
        float hh = h * 0.5f;
        float ux = hw + halo;
        float uy = hh + halo;
        float x0 = x - halo;
        float y0 = y - halo;
        float x1 = x + w + halo;
        float y1 = y + h + halo;
        Color c = WithAlpha(mist_tint, alpha);
        UiVertex v0{x0, y0, -ux, -uy, c.r, c.g, c.b, c.a, 6.0f, hw, hh};
        UiVertex v1{x1, y0,  ux, -uy, c.r, c.g, c.b, c.a, 6.0f, hw, hh};
        UiVertex v2{x1, y1,  ux,  uy, c.r, c.g, c.b, c.a, 6.0f, hw, hh};
        UiVertex v3{x0, y1, -ux,  uy, c.r, c.g, c.b, c.a, 6.0f, hw, hh};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);

        // Restrained inner hairline inset (faint, never harsh)
        float ins = std::floor(12.0f * s);
        if (w > 2.0f * ins + 40.0f && h > 2.0f * ins + 40.0f) {
            PushHair(x + ins, y + ins, w - 2.0f * ins, WithAlpha(CLR_FRAME_INNER, alpha), 1.0f);
            PushHair(x + ins, y + h - ins, w - 2.0f * ins, WithAlpha(CLR_FRAME_INNER, alpha), 1.0f);
        }
    }

    static float MeasureKeyCapW(FontAtlas& atlas, const std::wstring& key, float s) {
        float h = std::floor(24.0f * s);
        float tw = atlas.MeasureTextW(key, 1);
        return std::max(h, std::floor(tw + 14.0f * s));
    }

    float PushKeyCap(FontAtlas& atlas, const std::wstring& key, float x, float cy, float s, float alpha) {
        float tw = atlas.MeasureTextW(key, 1);
        float lh = atlas.LineHeight(1);
        float h = std::floor(24.0f * s);
        float w = std::max(h, std::floor(tw + 14.0f * s));
        float y = std::floor(cy - h * 0.5f);
        PushRoundRectFilled(x, y, w, h, WithAlpha(CLR_KEYCAP_BG, alpha));
        PushRoundRectBorder(x, y, w, h, WithAlpha(CLR_KEYCAP_BORDER, alpha));
        PushTextW(atlas, 1, x + (w - tw) * 0.5f, cy - lh * 0.5f, key, WithAlpha(CLR_TEXT_BRIGHT, alpha * 0.92f), 0.0f, false);
        return w;
    }

    void PushCheckbox(float x, float y, float sz, bool checked, bool highlighted, float alpha) {
        Color bg = checked ? RgbCol(26, 32, 58, 0.92f * alpha) : RgbCol(10, 12, 24, 0.85f * alpha);
        Color bd = checked
            ? WithAlpha(CLR_GOLD_BRIGHT, alpha * 0.95f)
            : (highlighted ? WithAlpha(CLR_TEXT_BRIGHT, alpha * 0.85f) : WithAlpha(CLR_MIST_FRAME, alpha * 0.50f));
        PushRect(x, y, sz, sz, bg);
        PushBorder(x, y, sz, sz, 1.3f, bd);
        if (checked) {
            Color ck = WithAlpha(CLR_TEXT_BRIGHT, alpha);
            float p0x = x + sz * 0.20f, p0y = y + sz * 0.52f;
            float p1x = x + sz * 0.43f, p1y = y + sz * 0.76f;
            float p2x = x + sz * 0.82f, p2y = y + sz * 0.25f;
            PushLine(p0x, p0y, p1x, p1y, 2.0f, ck);
            PushLine(p1x, p1y, p2x, p2y, 2.0f, ck);
        }
    }

    void PushSearchIcon(float cx, float cy, float r, Color c) {
        PushCircleOutline(cx, cy, r, 1.6f, c, 20);
        PushLine(cx + r * 0.72f, cy + r * 0.72f, cx + r * 1.48f, cy + r * 1.48f, 1.9f, c);
    }

    void PushCross(float cx, float cy, float r, float thickness, Color c) {
        PushLine(cx - r, cy - r, cx + r, cy + r, thickness, c);
        PushLine(cx - r, cy + r, cx + r, cy - r, thickness, c);
    }

    // Native game blue cursor sprite (Mode 7, loaded at runtime from host PE RT_CURSOR)
    void PushNativeCursorSprite(float x, float y, float w, float h, float hx, float hy, float alpha) {
        if (alpha <= 0.01f || w <= 0.5f || h <= 0.5f) return;
        float x0 = std::floor(x - hx);
        float y0 = std::floor(y - hy);
        UiVertex v0{x0,     y0,     0.0f, 0.0f, 1.0f, 1.0f, 1.0f, alpha, 7.0f, 0, 0};
        UiVertex v1{x0 + w, y0,     1.0f, 0.0f, 1.0f, 1.0f, 1.0f, alpha, 7.0f, 0, 0};
        UiVertex v2{x0 + w, y0 + h, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, alpha, 7.0f, 0, 0};
        UiVertex v3{x0,     y0 + h, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, alpha, 7.0f, 0, 0};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    // Fallback small blue Nightreign cursor (used only if host PE cursor resource is unavailable)
    void PushMouseCursorFallback(float x, float y, float s, float alpha) {
        if (alpha <= 0.01f) return;
        float k = std::clamp(s * 0.78f, 0.75f, 1.25f);
        float ax = 0.0f,      ay = 0.0f;
        float bx = 1.5f * k,  by = 15.5f * k;
        float cx = 5.5f * k,  cy = 12.2f * k;
        float dx = 8.2f * k,  dy = 17.5f * k;
        float ex = 11.5f * k, fy = 15.5f * k;
        float gx = 8.6f * k,  gy = 10.6f * k;
        float hx = 13.5f * k, hy = 9.0f * k;
        Color ol = RgbCol(24, 34, 62, 0.85f * alpha);
        PushLine(x + ax, y + ay, x + bx, y + by, 2.0f * k, ol);
        PushLine(x + bx, y + by, x + cx, y + cy, 2.0f * k, ol);
        PushLine(x + cx, y + cy, x + dx, y + dy, 2.0f * k, ol);
        PushLine(x + dx, y + dy, x + ex, y + fy, 2.0f * k, ol);
        PushLine(x + ex, y + fy, x + gx, y + gy, 2.0f * k, ol);
        PushLine(x + gx, y + gy, x + hx, y + hy, 2.0f * k, ol);
        PushLine(x + hx, y + hy, x + ax, y + ay, 2.0f * k, ol);
        Color body_l = RgbCol(152, 178, 236, 0.96f * alpha);
        Color body_r = RgbCol(126, 152, 214, 0.95f * alpha);
        PushTriangle(x + ax, y + ay, x + bx, y + by, x + cx, y + cy, body_l);
        PushTriangle(x + ax, y + ay, x + cx, y + cy, x + gx, y + gy, body_l);
        PushTriangle(x + ax, y + ay, x + gx, y + gy, x + hx, y + hy, body_r);
        PushTriangle(x + cx, y + cy, x + dx, y + dy, x + gx, y + gy, body_r);
        PushTriangle(x + dx, y + dy, x + ex, y + fy, x + gx, y + gy, body_r);
    }

    void PushTextW(FontAtlas& atlas, int slot, float x, float y, const std::wstring& ws, Color c, float max_w = 0.0f, bool shadow = true) {
        if (c.a <= 0.001f || ws.empty()) return;
        float pen_x = std::floor(x);
        float base_y = std::floor(y);
        float limit_x = (max_w > 0.0f) ? (pen_x + max_w) : 1e9f;
        Color sh_col{0.0f, 0.0f, 0.0f, c.a * 0.72f};

        for (size_t i = 0; i < ws.size(); ++i) {
            wchar_t ch = ws[i];
            if (ch == L'\r' || ch == L'\n') continue;
            const GlyphInfo& g = atlas.GetGlyph(static_cast<uint32_t>(ch), slot);

            if (max_w > 0.0f && pen_x + g.advance > limit_x) {
                if (i + 1 < ws.size()) {
                    const GlyphInfo& ell = atlas.GetGlyph(0x2026, slot); // …
                    if (ell.w > 0.0f && pen_x + ell.advance <= limit_x + ell.advance) {
                        if (shadow) EmitGlyph(pen_x + 1.3f, base_y + 1.8f, ell, sh_col);
                        EmitGlyph(pen_x, base_y, ell, c);
                    }
                }
                break;
            }
            if (g.w > 0.0f && g.h > 0.0f) {
                if (shadow) EmitGlyph(pen_x + 1.3f, base_y + 1.8f, g, sh_col);
                EmitGlyph(pen_x, base_y, g, c);
            }
            pen_x += g.advance;
        }
    }

    void PushTextUtf8(FontAtlas& atlas, int slot, float x, float y, const std::string& utf8, Color c, float max_w = 0.0f, bool shadow = true) {
        PushTextW(atlas, slot, x, y, Utf8ToWide(utf8), c, max_w, shadow);
    }

private:
    void EmitGlyph(float x, float y, const GlyphInfo& g, Color c) {
        float gx = x + g.x_offset;
        float gy = y + g.y_offset;
        UiVertex v0{gx,       gy,       g.u0, g.v0, c.r, c.g, c.b, c.a, 1.0f, 0, 0};
        UiVertex v1{gx + g.w, gy,       g.u1, g.v0, c.r, c.g, c.b, c.a, 1.0f, 0, 0};
        UiVertex v2{gx + g.w, gy + g.h, g.u1, g.v1, c.r, c.g, c.b, c.a, 1.0f, 0, 0};
        UiVertex v3{gx,       gy + g.h, g.u0, g.v1, c.r, c.g, c.b, c.a, 1.0f, 0, 0};
        m_verts.push_back(v0); m_verts.push_back(v1); m_verts.push_back(v2);
        m_verts.push_back(v0); m_verts.push_back(v2); m_verts.push_back(v3);
    }

    std::vector<UiVertex> m_verts;
};

// Native game cursor metadata (populated at runtime from host executable RT_CURSOR)
inline std::atomic<bool> g_native_cursor_ready{false};
inline int g_native_cursor_w = 32;
inline int g_native_cursor_h = 32;
inline int g_native_cursor_hx = 0;
inline int g_native_cursor_hy = 0;

inline bool LoadHostCursorRgba(std::vector<uint8_t>& out_rgba, int& out_w, int& out_h, int& out_hx, int& out_hy) {
    HMODULE hmod = GetModuleHandleW(nullptr);
    if (!hmod) return false;

    struct EnumCtx { LPCWSTR found_name = nullptr; } ctx;
    auto enum_cb = [](HMODULE, LPCWSTR, LPWSTR lpName, LONG_PTR lParam) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lParam);
        if (IS_INTRESOURCE(lpName)) {
            c->found_name = lpName;
            return FALSE; // take first cursor resource
        }
        return TRUE;
    };
    const LPCWSTR kRtCursorW = MAKEINTRESOURCEW(1);
    EnumResourceNamesW(hmod, kRtCursorW, enum_cb, reinterpret_cast<LONG_PTR>(&ctx));
    if (!ctx.found_name) ctx.found_name = MAKEINTRESOURCEW(1);

    HRSRC hres = FindResourceW(hmod, ctx.found_name, kRtCursorW);
    if (!hres) return false;
    DWORD sz = SizeofResource(hmod, hres);
    if (sz < 4 + sizeof(BITMAPINFOHEADER)) return false;
    HGLOBAL hglob = LoadResource(hmod, hres);
    if (!hglob) return false;
    const uint8_t* raw = static_cast<const uint8_t*>(LockResource(hglob));
    if (!raw) return false;

    uint16_t hx = 0, hy = 0;
    std::memcpy(&hx, raw, 2);
    std::memcpy(&hy, raw + 2, 2);

    BITMAPINFOHEADER bih{};
    std::memcpy(&bih, raw + 4, sizeof(bih));
    if (bih.biSize < sizeof(BITMAPINFOHEADER) || bih.biBitCount != 32 || bih.biWidth <= 0 || bih.biWidth > 128) {
        return false;
    }
    int w = static_cast<int>(bih.biWidth);
    int h = static_cast<int>(std::abs(bih.biHeight) / 2);
    if (h <= 0 || h > 128) return false;

    size_t pix_off = 4 + static_cast<size_t>(bih.biSize);
    size_t pix_bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    if (pix_off + pix_bytes > sz) return false;

    out_rgba.resize(pix_bytes);
    bool bottom_up = (bih.biHeight > 0);
    for (int y = 0; y < h; ++y) {
        int sy = bottom_up ? (h - 1 - y) : y;
        const uint8_t* src_row = raw + pix_off + static_cast<size_t>(sy) * static_cast<size_t>(w) * 4;
        uint8_t* dst_row = out_rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        for (int x = 0; x < w; ++x) {
            dst_row[x * 4 + 0] = src_row[x * 4 + 2]; // R
            dst_row[x * 4 + 1] = src_row[x * 4 + 1]; // G
            dst_row[x * 4 + 2] = src_row[x * 4 + 0]; // B
            dst_row[x * 4 + 3] = src_row[x * 4 + 3]; // A
        }
    }
    out_w = w;
    out_h = h;
    out_hx = static_cast<int>(hx);
    out_hy = static_cast<int>(hy);
    return true;
}

// ============================================================
// Background-Built Catalog Handoff
// ============================================================
inline std::mutex g_prebuilt_cat_mtx;
inline catalog::LiveCatalog g_prebuilt_cat;
inline std::atomic<bool> g_prebuilt_cat_ready{false};

inline void PublishPrebuiltCatalog(catalog::LiveCatalog&& built) {
    {
        std::lock_guard<std::mutex> lock(g_prebuilt_cat_mtx);
        g_prebuilt_cat = std::move(built);
    }
    g_prebuilt_cat_ready.store(true, std::memory_order_release);
}

// ============================================================
// Forward Declarations for Input Sync
// ============================================================
inline HWND g_game_hwnd = nullptr;
inline void WakeWindowThreadForInputSync() {
    if (g_game_hwnd && IsWindow(g_game_hwnd)) {
        PostMessageW(g_game_hwnd, WM_NULL, 0, 0);
    }
}

// ============================================================
// In-Game Chinese IME Host (DirectInput release + RIDEV_NOLEGACY strip + IMM32)
// Dynamically loads imm32.dll so PE imports remain minimal.
// ============================================================
namespace ime_host {

struct ImmApi {
    using FnGetCtx     = HIMC(WINAPI*)(HWND);
    using FnRelCtx     = BOOL(WINAPI*)(HWND, HIMC);
    using FnCreateCtx  = HIMC(WINAPI*)();
    using FnDestroyCtx = BOOL(WINAPI*)(HIMC);
    using FnAssocCtx   = HIMC(WINAPI*)(HWND, HIMC);
    using FnGetCompW   = LONG(WINAPI*)(HIMC, DWORD, LPVOID, DWORD);
    using FnSetCompWnd = BOOL(WINAPI*)(HIMC, LPCOMPOSITIONFORM);
    using FnSetCandWnd = BOOL(WINAPI*)(HIMC, LPCANDIDATEFORM);
    using FnNotify     = BOOL(WINAPI*)(HIMC, DWORD, DWORD, DWORD);

    HMODULE      mod = nullptr;
    FnGetCtx     GetContext = nullptr;
    FnRelCtx     ReleaseContext = nullptr;
    FnCreateCtx  CreateContext = nullptr;
    FnDestroyCtx DestroyContext = nullptr;
    FnAssocCtx   AssociateContext = nullptr;
    FnGetCompW   GetCompositionStringW = nullptr;
    FnSetCompWnd SetCompositionWindow = nullptr;
    FnSetCandWnd SetCandidateWindow = nullptr;
    FnNotify     NotifyIME = nullptr;
    bool         tried = false;

    bool EnsureLoaded() {
        if (tried) return (GetContext && ReleaseContext && AssociateContext && GetCompositionStringW);
        tried = true;
        mod = GetModuleHandleW(L"imm32.dll");
        if (!mod) mod = LoadLibraryW(L"imm32.dll");
        if (!mod) return false;
        GetContext            = reinterpret_cast<FnGetCtx>(GetProcAddress(mod, "ImmGetContext"));
        ReleaseContext        = reinterpret_cast<FnRelCtx>(GetProcAddress(mod, "ImmReleaseContext"));
        CreateContext         = reinterpret_cast<FnCreateCtx>(GetProcAddress(mod, "ImmCreateContext"));
        DestroyContext        = reinterpret_cast<FnDestroyCtx>(GetProcAddress(mod, "ImmDestroyContext"));
        AssociateContext      = reinterpret_cast<FnAssocCtx>(GetProcAddress(mod, "ImmAssociateContext"));
        GetCompositionStringW = reinterpret_cast<FnGetCompW>(GetProcAddress(mod, "ImmGetCompositionStringW"));
        SetCompositionWindow  = reinterpret_cast<FnSetCompWnd>(GetProcAddress(mod, "ImmSetCompositionWindow"));
        SetCandidateWindow    = reinterpret_cast<FnSetCandWnd>(GetProcAddress(mod, "ImmSetCandidateWindow"));
        NotifyIME             = reinterpret_cast<FnNotify>(GetProcAddress(mod, "ImmNotifyIME"));
        return (GetContext && ReleaseContext && AssociateContext && GetCompositionStringW);
    }
};

inline ImmApi                  g_imm;
inline std::atomic<bool>       want{false};
inline std::atomic<bool>       loop_translates{false};
inline std::atomic<LONG>       caret_x{-1};
inline std::atomic<LONG>       caret_y{-1};
inline std::atomic<LONG>       caret_h{0};
inline UINT                    wake_msg = 0;
inline thread_local bool       self_translate = false;

// Window-thread state
inline bool                        on = false;
inline bool                        swapped = false;
inline HIMC                        ours = nullptr;
inline HIMC                        prev = nullptr;
inline std::vector<RAWINPUTDEVICE> stripped_raw;
inline uint64_t                    next_raw_check_ms = 0;

// Composition string shared between window thread & render thread
inline std::mutex              compose_mtx;
inline std::wstring            compose_w;
inline std::atomic<uint64_t>   compose_ended_ms{0};

// Game DirectInput thread keyboard release tracking
inline bool                    di_kbd_released = false;
inline IDirectInputDevice8W*   di_kbd_dev = nullptr;

inline void SetCompose(const std::wstring& s) {
    bool was_non_empty = false;
    {
        std::lock_guard<std::mutex> lock(compose_mtx);
        was_non_empty = !compose_w.empty();
        compose_w = s;
    }
    if (was_non_empty && s.empty()) {
        compose_ended_ms.store(GetTickCount64(), std::memory_order_relaxed);
    }
}

inline std::wstring GetCompose() {
    std::lock_guard<std::mutex> lock(compose_mtx);
    return compose_w;
}

inline bool IsComposing() {
    {
        std::lock_guard<std::mutex> lock(compose_mtx);
        if (!compose_w.empty()) return true;
    }
    uint64_t ended = compose_ended_ms.load(std::memory_order_relaxed);
    return ended != 0 && (GetTickCount64() - ended) < 150ULL;
}

inline void SetWant(bool enable) {
    bool prev_want = want.exchange(enable, std::memory_order_acq_rel);
    if (prev_want != enable) {
        if (!wake_msg) wake_msg = RegisterWindowMessageW(L"NRDO_ImeSync");
        if (g_game_hwnd && IsWindow(g_game_hwnd)) {
            PostMessageW(g_game_hwnd, wake_msg, 0, 0);
        }
    }
}

inline void UpdateCaretFromBackbuffer(HWND hwnd, float bb_x, float bb_y, float bb_h) {
    if (!hwnd) return;
    RECT rc{};
    uint32_t bw = g_bb_width.load(std::memory_order_relaxed);
    uint32_t bh = g_bb_height.load(std::memory_order_relaxed);
    if (bw == 0 || bh == 0 || !GetClientRect(hwnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
    float sx = static_cast<float>(rc.right - rc.left) / static_cast<float>(bw);
    float sy = static_cast<float>(rc.bottom - rc.top) / static_cast<float>(bh);
    caret_x.store(static_cast<LONG>(std::lround(bb_x * sx)), std::memory_order_relaxed);
    caret_y.store(static_cast<LONG>(std::lround(bb_y * sy)), std::memory_order_relaxed);
    caret_h.store(static_cast<LONG>(std::lround(bb_h * sy)), std::memory_order_relaxed);
}

inline void PlaceIme(HWND h) {
    if (!g_imm.EnsureLoaded() || !g_imm.SetCompositionWindow || !g_imm.SetCandidateWindow) return;
    LONG x = caret_x.load(std::memory_order_relaxed);
    LONG y = caret_y.load(std::memory_order_relaxed);
    LONG ch = caret_h.load(std::memory_order_relaxed);
    if (x < 0) return;
    HIMC c = g_imm.GetContext(h);
    if (!c) return;
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos = {x, y};
    g_imm.SetCompositionWindow(c, &cf);
    CANDIDATEFORM cand{};
    cand.dwIndex = 0;
    cand.dwStyle = CFS_EXCLUDE;
    cand.ptCurrentPos = {x, y + ch};
    cand.rcArea = {x, y, x + 2, y + ch};
    g_imm.SetCandidateWindow(c, &cand);
    g_imm.ReleaseContext(h, c);
}

inline void ToggleLegacyRawKeyboard(HWND h, bool open_typing) {
    UINT count = 0;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1) || count == 0) {
        if (!open_typing) stripped_raw.clear();
        return;
    }
    std::vector<RAWINPUTDEVICE> now(count);
    if (GetRegisteredRawInputDevices(now.data(), &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1)) return;
    now.resize(count);
    for (const RAWINPUTDEVICE& d : now) {
        if (d.usUsagePage != 1 || d.usUsage != 6) continue; // keyboard
        if (open_typing) {
            if (!(d.dwFlags & RIDEV_NOLEGACY) || (d.hwndTarget && d.hwndTarget != h)) continue;
            RAWINPUTDEVICE w = d;
            w.dwFlags &= ~(RIDEV_NOLEGACY | RIDEV_APPKEYS);
            if (RegisterRawInputDevices(&w, 1, sizeof(w))) {
                stripped_raw.push_back(d);
            }
        } else {
            for (const RAWINPUTDEVICE& was : stripped_raw) {
                if (d.hwndTarget == was.hwndTarget &&
                    d.dwFlags == (was.dwFlags & ~(RIDEV_NOLEGACY | RIDEV_APPKEYS))) {
                    RAWINPUTDEVICE r = was;
                    RegisterRawInputDevices(&r, 1, sizeof(r));
                }
            }
        }
    }
    if (!open_typing) stripped_raw.clear();
}

inline void Sync(HWND h) {
    const bool w = want.load(std::memory_order_acquire);
    if (w && !on) {
        on = true;
        const char* ctx_kind = "none";
        if (g_imm.EnsureLoaded()) {
            HIMC cur = g_imm.GetContext(h);
            if (cur) {
                ctx_kind = "window";
                g_imm.ReleaseContext(h, cur);
            } else if (g_imm.CreateContext) {
                if (!ours) ours = g_imm.CreateContext();
                if (ours) {
                    prev = g_imm.AssociateContext(h, ours);
                    swapped = true;
                    ctx_kind = "ours";
                }
            }
        }
        ToggleLegacyRawKeyboard(h, true);
        next_raw_check_ms = GetTickCount64() + 500ULL;
        PlaceIme(h);
        Log("[Overlay:IME] Typing ON (ctx=%s, raw_stripped=%zu, loop_translates=%d).",
            ctx_kind, stripped_raw.size(), loop_translates.load(std::memory_order_relaxed) ? 1 : 0);
    } else if (!w && on) {
        on = false;
        if (g_imm.EnsureLoaded()) {
            if (HIMC c = g_imm.GetContext(h)) {
                if (g_imm.NotifyIME) g_imm.NotifyIME(c, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
                g_imm.ReleaseContext(h, c);
            }
            if (swapped) {
                g_imm.AssociateContext(h, prev);
                swapped = false;
                prev = nullptr;
            }
        }
        ToggleLegacyRawKeyboard(h, false);
        SetCompose(L"");
    } else if (on && GetTickCount64() >= next_raw_check_ms) {
        next_raw_check_ms = GetTickCount64() + 500ULL;
        ToggleLegacyRawKeyboard(h, true);
    }
}

inline std::wstring ReadCompString(HIMC c, DWORD which) {
    if (!g_imm.GetCompositionStringW) return {};
    LONG bytes = g_imm.GetCompositionStringW(c, which, nullptr, 0);
    if (bytes <= 0) return {};
    std::wstring s(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
    g_imm.GetCompositionStringW(c, which, s.data(), static_cast<DWORD>(bytes));
    while (!s.empty() && s.back() == L'\0') s.pop_back();
    return s;
}

template <class OnResult>
inline bool HandleMessage(HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT* out_res, OnResult&& on_result) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        if (!loop_translates.load(std::memory_order_relaxed)) {
            MSG m{};
            m.hwnd = h;
            m.message = msg;
            m.wParam = wp;
            m.lParam = lp;
            m.time = GetMessageTime();
            DWORD p = GetMessagePos();
            m.pt = {GET_X_LPARAM(p), GET_Y_LPARAM(p)};
            self_translate = true;
            TranslateMessage(&m);
            self_translate = false;
        }
        return false;
    }

    switch (msg) {
        case WM_IME_SETCONTEXT:
            *out_res = DefWindowProcW(h, msg, wp, lp & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW));
            return true;
        case WM_IME_STARTCOMPOSITION:
            PlaceIme(h);
            *out_res = 0;
            return true;
        case WM_IME_COMPOSITION:
            if (g_imm.EnsureLoaded()) {
                if (HIMC c = g_imm.GetContext(h)) {
                    if (lp & GCS_RESULTSTR) {
                        std::wstring r = ReadCompString(c, GCS_RESULTSTR);
                        if (!r.empty()) on_result(r);
                    }
                    if (lp & GCS_COMPSTR) {
                        SetCompose(ReadCompString(c, GCS_COMPSTR));
                    } else if (lp & GCS_RESULTSTR) {
                        SetCompose(L"");
                    }
                    g_imm.ReleaseContext(h, c);
                }
            }
            PlaceIme(h);
            *out_res = 0;
            return true;
        case WM_IME_ENDCOMPOSITION:
            SetCompose(L"");
            *out_res = 0;
            return true;
        case WM_IME_CHAR:
            *out_res = 0; // already delivered via GCS_RESULTSTR
            return true;
        case WM_IME_NOTIFY:
            if (wp == IMN_OPENCANDIDATE || wp == IMN_CHANGECANDIDATE) PlaceIme(h);
            *out_res = DefWindowProcW(h, msg, wp, lp);
            return true;
        case WM_IME_REQUEST:
        case WM_IME_CONTROL:
        case WM_IME_SELECT:
        case WM_IME_KEYDOWN:
        case WM_IME_KEYUP:
            *out_res = DefWindowProcW(h, msg, wp, lp);
            return true;
        default:
            return false;
    }
}

inline bool OnDirectInputKeyboardPoll(IDirectInputDevice8W* dev) {
    if (want.load(std::memory_order_relaxed)) {
        if (dev && dev->Unacquire() == DI_OK) {
            di_kbd_released = true;
            di_kbd_dev = dev;
        }
        return true;
    }
    if (di_kbd_released && di_kbd_dev == dev && dev) {
        di_kbd_released = false;
        di_kbd_dev = nullptr;
        dev->Acquire();
    }
    return false;
}

} // namespace ime_host

// ============================================================
// UI Interaction State & Multi-Column Grid + Hover Tooltip
// ============================================================
enum class TabKind : int {
    WeaponPassive = 0, // 武器词条
    DormantBuff   = 1, // 潜在能力
};

struct UiEvent {
    enum Type {
        MouseMove,
        MouseDown,
        MouseUp,
        MouseWheel,
        KeyDown,
        CharInput,
        GamepadAction,
    } type;
    float x = 0, y = 0;
    int delta = 0;
    uint32_t code = 0;
};

enum GamepadAct : uint32_t {
    GP_UP = 1,
    GP_DOWN,
    GP_LEFT,
    GP_RIGHT,
    GP_PAGE_UP,
    GP_PAGE_DOWN,
    GP_CONFIRM,
    GP_CANCEL,
    GP_TAB_PREV,
    GP_TAB_NEXT,
    GP_FILTER_SEL,
    GP_CLEAR_TAB,
};

struct OverlayState {
    static constexpr int GRID_COLS = 3;

    std::atomic<bool> open{false};
    std::atomic<bool> pending_open{false};

    std::mutex evt_mtx;
    std::vector<UiEvent> events;

    catalog::LiveCatalog cat;
    std::unordered_set<std::string> sel_buffs;
    std::unordered_set<std::string> sel_weps;

    TabKind tab = TabKind::WeaponPassive;
    std::wstring search_w;
    bool search_focused = false;
    bool only_selected = false;
    bool use_gamepad_hints = false;

    std::vector<size_t> filtered_indices;
    int scroll_row = 0;   // top visible grid row
    int focus_idx = 0;    // focused item index in filtered_indices
    int hover_idx = -1;   // mouse-hovered item index in filtered_indices
    bool key_nav_active = false;
    bool dragging_scrollbar = false;

    float mouse_x = -1.0f;
    float mouse_y = -1.0f;
    bool  has_mouse_pos = false;

    // Smooth UI animation clocks
    uint64_t last_frame_ms = 0;
    float anim_time = 0.0f;
    float open_t = 0.0f;
    float tab_anim_pos = 0.0f;
    int   tip_prev_idx = -1;
    float tip_fade_t = 0.0f;

    uint64_t clear_confirm_until_ms = 0;
    uint64_t status_until_ms = 0;
    uint64_t status_started_ms = 0;
    std::wstring status_msg;
    bool status_is_warn = false;

    // Layout rects updated each frame for hit-testing
    Rect r_panel{};
    Rect r_close{};
    Rect r_tab_wep{};
    Rect r_tab_buff{};
    Rect r_search{};
    Rect r_search_clear{};
    Rect r_only_sel{};
    Rect r_select_all{};
    Rect r_clear_btn{};
    Rect r_grid{};
    Rect r_scrollbar{};
    float cell_w = 320.0f;
    float col_gap = 20.0f;
    float row_h = 44.0f;
    int visible_rows = 11;

    // Input debounce right after opening
    uint64_t opened_at_ms = 0;
    uint64_t last_cat_retry_ms = 0;
    uint64_t last_synced_cfg_rev = 0;

    // Gamepad edge/repeat state
    WORD prev_pad_buttons = 0xFFFF;
    uint64_t repeat_next_ms = 0;
    int repeat_dir = 0; // 1=up, 2=down, 3=left, 4=right

    const std::vector<catalog::CatalogGroup>& ActiveGroups() const {
        return (tab == TabKind::WeaponPassive) ? cat.weapon_groups : cat.buff_groups;
    }

    std::unordered_set<std::string>& ActiveSelection() {
        return (tab == TabKind::WeaponPassive) ? sel_weps : sel_buffs;
    }

    int TotalGridRows() const {
        int n = static_cast<int>(filtered_indices.size());
        return (n + GRID_COLS - 1) / GRID_COLS;
    }

    int HitTestGrid(float mx, float my) const {
        if (r_grid.w <= 1.0f || !r_grid.contains(mx, my)) return -1;
        int rel_row = static_cast<int>((my - r_grid.y) / std::max(1.0f, row_h));
        if (rel_row < 0 || rel_row >= visible_rows) return -1;
        float stride = cell_w + col_gap;
        if (stride <= 1.0f) return -1;
        float rx = mx - r_grid.x;
        int col = static_cast<int>(rx / stride);
        if (col < 0 || col >= GRID_COLS) return -1;
        float in_cell_x = rx - static_cast<float>(col) * stride;
        if (in_cell_x > cell_w) return -1; // inside gutter between columns
        int idx = (scroll_row + rel_row) * GRID_COLS + col;
        return (idx >= 0 && idx < static_cast<int>(filtered_indices.size())) ? idx : -1;
    }

    Rect GridCellRect(int idx) const {
        int row = idx / GRID_COLS;
        int col = idx % GRID_COLS;
        float cx = r_grid.x + static_cast<float>(col) * (cell_w + col_gap);
        float cy = r_grid.y + static_cast<float>(row - scroll_row) * row_h;
        return {cx, cy, cell_w, row_h};
    }

    void SetStatus(const std::wstring& msg, uint64_t duration_ms = 2400ULL, bool warn = false) {
        uint64_t now = GetTickCount64();
        status_msg = msg;
        status_started_ms = now;
        status_until_ms = now + duration_ms;
        status_is_warn = warn;
    }

    void SyncLiveMousePos(float mx, float my) {
        if (!has_mouse_pos || std::fabs(mx - mouse_x) > 1.5f || std::fabs(my - mouse_y) > 1.5f) {
            if (has_mouse_pos) {
                use_gamepad_hints = false;
                key_nav_active = false;
            }
            mouse_x = mx;
            mouse_y = my;
            has_mouse_pos = true;
            hover_idx = HitTestGrid(mouse_x, mouse_y);
        }
    }

    bool PullPrebuiltCatalogIfAvailable() {
        if (cat.loaded) return true;
        if (g_prebuilt_cat_ready.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(g_prebuilt_cat_mtx);
            if (g_prebuilt_cat.loaded) {
                cat = g_prebuilt_cat;
                SyncFromConfig();
                RebuildFiltered();
                return true;
            }
        }
        return false;
    }

    void SyncFromConfig() {
        auto cfg = GetConfigSnapshot();
        last_synced_cfg_rev = cfg.revision;
        sel_buffs.clear();
        for (const auto& g : cat.buff_groups) {
            for (int32_t id : g.all_ids) {
                if (cfg.whitelist_buff_ids.count(id)) {
                    sel_buffs.insert(g.group_name);
                    break;
                }
            }
        }
        sel_weps.clear();
        for (const auto& g : cat.weapon_groups) {
            for (int32_t id : g.all_ids) {
                if (cfg.whitelist_effect_ids.count(id)) {
                    sel_weps.insert(g.group_name);
                    break;
                }
            }
        }
    }

    void RebuildFiltered() {
        filtered_indices.clear();
        const auto& groups = ActiveGroups();
        const auto& sel = ActiveSelection();
        std::string q_lower = catalog::ToLowerAscii(WideToUtf8(search_w));

        for (size_t i = 0; i < groups.size(); ++i) {
            const auto& g = groups[i];
            if (only_selected && sel.count(g.group_name) == 0) continue;
            if (!q_lower.empty()) {
                bool match = (g.group_name_lower.find(q_lower) != std::string::npos) ||
                             (g.info_lower.find(q_lower) != std::string::npos) ||
                             (catalog::ToLowerAscii(g.display_values).find(q_lower) != std::string::npos);
                if (!match) continue;
            }
            filtered_indices.push_back(i);
        }

        int total = static_cast<int>(filtered_indices.size());
        if (total <= 0) {
            scroll_row = 0;
            focus_idx = 0;
            hover_idx = -1;
        } else {
            focus_idx = std::clamp(focus_idx, 0, total - 1);
            int max_scroll = std::max(0, TotalGridRows() - std::max(1, visible_rows));
            scroll_row = std::clamp(scroll_row, 0, max_scroll);
            if (has_mouse_pos) hover_idx = HitTestGrid(mouse_x, mouse_y);
        }
    }

    void EnsureFocusVisible() {
        int total = static_cast<int>(filtered_indices.size());
        if (total <= 0) return;
        focus_idx = std::clamp(focus_idx, 0, total - 1);
        int frow = focus_idx / GRID_COLS;
        int vr = std::max(1, visible_rows);
        if (frow < scroll_row) scroll_row = frow;
        if (frow >= scroll_row + vr) scroll_row = frow - vr + 1;
        int max_scroll = std::max(0, TotalGridRows() - vr);
        scroll_row = std::clamp(scroll_row, 0, max_scroll);
    }

    void CommitSelectionToMod(const std::wstring& toast_override = {}, bool show_toast = true) {
        std::vector<int32_t> buff_ids;
        for (const auto& g : cat.buff_groups) {
            if (sel_buffs.count(g.group_name)) {
                for (int32_t id : g.highest_ids) buff_ids.push_back(id);
            }
        }
        std::sort(buff_ids.begin(), buff_ids.end());
        buff_ids.erase(std::unique(buff_ids.begin(), buff_ids.end()), buff_ids.end());

        std::vector<int32_t> wep_ids;
        for (const auto& g : cat.weapon_groups) {
            if (sel_weps.count(g.group_name)) {
                for (int32_t id : g.all_ids) wep_ids.push_back(id);
            }
        }
        std::sort(wep_ids.begin(), wep_ids.end());
        wep_ids.erase(std::unique(wep_ids.begin(), wep_ids.end()), wep_ids.end());

        ApplyOverlaySelection(buff_ids, cat.lower_to_higher_pairs, wep_ids);
        last_synced_cfg_rev = GetConfigSnapshot().revision;
        if (show_toast) {
            if (!toast_override.empty()) {
                SetStatus(toast_override);
            } else {
                SetStatus(L"\u5DF2\u4FDD\u5B58"); // 已保存
            }
        }
    }

    void ToggleFilteredItem(int filt_idx) {
        if (filt_idx < 0 || filt_idx >= static_cast<int>(filtered_indices.size())) return;
        const auto& g = ActiveGroups()[filtered_indices[static_cast<size_t>(filt_idx)]];
        auto& sel = ActiveSelection();
        if (sel.count(g.group_name)) {
            sel.erase(g.group_name);
        } else {
            sel.insert(g.group_name);
        }
        clear_confirm_until_ms = 0;
        CommitSelectionToMod();
        if (only_selected) RebuildFiltered();
    }

    void HandleSelectAllFiltered() {
        clear_confirm_until_ms = 0;
        if (filtered_indices.empty()) return;
        const auto& groups = ActiveGroups();
        auto& sel = ActiveSelection();
        size_t added = 0;
        for (size_t idx : filtered_indices) {
            if (sel.insert(groups[idx].group_name).second) ++added;
        }
        if (added == 0) {
            SetStatus(L"\u5DF2\u5168\u9009"); // 已全选
            return;
        }
        CommitSelectionToMod({}, false);
    }

    void HandleClearTab() {
        auto& sel = ActiveSelection();
        if (sel.empty()) return;
        uint64_t now = GetTickCount64();
        if (now <= clear_confirm_until_ms) {
            sel.clear();
            clear_confirm_until_ms = 0;
            CommitSelectionToMod(L"\u5DF2\u4FDD\u5B58", true);
            RebuildFiltered();
        } else {
            clear_confirm_until_ms = now + 2500ULL;
        }
    }

    void SwitchTab(TabKind next) {
        if (tab == next) return;
        tab = next;
        scroll_row = 0;
        focus_idx = 0;
        hover_idx = -1;
        tip_prev_idx = -1;
        tip_fade_t = 0.0f;
        clear_confirm_until_ms = 0;
        RebuildFiltered();
    }

    void SetSearchFocused(bool focused) {
        search_focused = focused;
        ime_host::SetWant(open.load(std::memory_order_relaxed) && focused);
    }

    void OpenNow() {
        if (!PullPrebuiltCatalogIfAvailable() && !cat.loaded) {
            catalog::BuildLiveCatalog(cat, false);
        }
        SyncFromConfig();
        SetSearchFocused(false);
        dragging_scrollbar = false;
        key_nav_active = false;
        clear_confirm_until_ms = 0;
        status_until_ms = 0;
        tip_prev_idx = -1;
        tip_fade_t = 0.0f;
        r_panel = {};
        RebuildFiltered();

        {
            std::lock_guard<std::mutex> lock(evt_mtx);
            events.clear();
        }
        uint64_t now = GetTickCount64();
        opened_at_ms = now;
        last_frame_ms = now;
        open_t = 0.0f;
        tab_anim_pos = (tab == TabKind::WeaponPassive) ? 0.0f : 1.0f;
        prev_pad_buttons = 0xFFFF;
        repeat_dir = 0;
        open.store(true, std::memory_order_release);
        WakeWindowThreadForInputSync();
        Log("[Overlay] Opened (wepGroups=%zu, buffGroups=%zu, loaded=%d).",
            cat.weapon_groups.size(), cat.buff_groups.size(), cat.loaded ? 1 : 0);
    }

    void CloseNow() {
        open.store(false, std::memory_order_release);
        SetSearchFocused(false);
        dragging_scrollbar = false;
        clear_confirm_until_ms = 0;
        WakeWindowThreadForInputSync();
        Log("[Overlay] Closed.");
    }

    void PushEvent(const UiEvent& ev) {
        std::lock_guard<std::mutex> lock(evt_mtx);
        if (events.size() < 256) events.push_back(ev);
    }

    void ProcessEvents() {
        std::vector<UiEvent> batch;
        {
            std::lock_guard<std::mutex> lock(evt_mtx);
            batch.swap(events);
        }

        int total = static_cast<int>(filtered_indices.size());
        int vr = std::max(1, visible_rows);
        int max_scroll = std::max(0, TotalGridRows() - vr);
        uint64_t since_open = GetTickCount64() - opened_at_ms;

        for (const auto& ev : batch) {
            if (!open.load(std::memory_order_relaxed)) break;

            switch (ev.type) {
                case UiEvent::MouseMove: {
                    use_gamepad_hints = false;
                    key_nav_active = false;
                    mouse_x = ev.x;
                    mouse_y = ev.y;
                    has_mouse_pos = true;
                    if (dragging_scrollbar && max_scroll > 0 && r_scrollbar.h > 1.0f) {
                        float t = std::clamp((mouse_y - r_scrollbar.y) / r_scrollbar.h, 0.0f, 1.0f);
                        scroll_row = std::clamp(static_cast<int>(std::lround(t * max_scroll)), 0, max_scroll);
                    }
                    hover_idx = HitTestGrid(mouse_x, mouse_y);
                    break;
                }
                case UiEvent::MouseUp: {
                    dragging_scrollbar = false;
                    break;
                }
                case UiEvent::MouseDown: {
                    use_gamepad_hints = false;
                    key_nav_active = false;
                    mouse_x = ev.x;
                    mouse_y = ev.y;
                    has_mouse_pos = true;
                    if (r_panel.w <= 1.0f || since_open < 220ULL) break;
                    if (!r_panel.contains(mouse_x, mouse_y) || r_close.contains(mouse_x, mouse_y)) {
                        CloseNow();
                        return;
                    }
                    if (r_tab_wep.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(false);
                        SwitchTab(TabKind::WeaponPassive);
                    } else if (r_tab_buff.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(false);
                        SwitchTab(TabKind::DormantBuff);
                    } else if (r_search_clear.contains(mouse_x, mouse_y) && !search_w.empty()) {
                        search_w.clear();
                        RebuildFiltered();
                    } else if (r_search.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(true);
                    } else if (r_only_sel.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(false);
                        only_selected = !only_selected;
                        scroll_row = 0;
                        focus_idx = 0;
                        RebuildFiltered();
                    } else if (r_select_all.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(false);
                        HandleSelectAllFiltered();
                    } else if (r_clear_btn.contains(mouse_x, mouse_y)) {
                        SetSearchFocused(false);
                        HandleClearTab();
                    } else if (r_scrollbar.contains(mouse_x, mouse_y) && max_scroll > 0) {
                        SetSearchFocused(false);
                        dragging_scrollbar = true;
                        float t = std::clamp((mouse_y - r_scrollbar.y) / r_scrollbar.h, 0.0f, 1.0f);
                        scroll_row = std::clamp(static_cast<int>(std::lround(t * max_scroll)), 0, max_scroll);
                    } else {
                        int hit = HitTestGrid(mouse_x, mouse_y);
                        SetSearchFocused(false);
                        if (hit >= 0 && hit < total) {
                            focus_idx = hit;
                            ToggleFilteredItem(hit);
                            total = static_cast<int>(filtered_indices.size());
                            max_scroll = std::max(0, TotalGridRows() - vr);
                        }
                    }
                    break;
                }
                case UiEvent::MouseWheel: {
                    use_gamepad_hints = false;
                    if (max_scroll > 0) {
                        int step = (ev.delta > 0) ? -2 : 2;
                        scroll_row = std::clamp(scroll_row + step, 0, max_scroll);
                        if (has_mouse_pos) hover_idx = HitTestGrid(mouse_x, mouse_y);
                    }
                    break;
                }
                case UiEvent::KeyDown: {
                    use_gamepad_hints = false;
                    if (ev.code == VK_ESCAPE) {
                        if (since_open < 200ULL) break;
                        if (search_focused) {
                            if (!search_w.empty()) {
                                search_w.clear();
                                RebuildFiltered();
                            }
                            SetSearchFocused(false);
                        } else {
                            CloseNow();
                            return;
                        }
                    } else if (ev.code == VK_BACK) {
                        if (!search_w.empty()) {
                            search_w.pop_back();
                            RebuildFiltered();
                        }
                    } else if (ev.code == VK_TAB) {
                        SetSearchFocused(false);
                        SwitchTab(tab == TabKind::WeaponPassive ? TabKind::DormantBuff : TabKind::WeaponPassive);
                    } else if (ev.code == VK_UP) {
                        if (total > 0) {
                            key_nav_active = true;
                            if (focus_idx >= GRID_COLS) focus_idx -= GRID_COLS;
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_DOWN) {
                        if (total > 0) {
                            key_nav_active = true;
                            focus_idx = std::min(total - 1, focus_idx + GRID_COLS);
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_LEFT && !search_focused) {
                        if (total > 0) {
                            key_nav_active = true;
                            focus_idx = std::max(0, focus_idx - 1);
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_RIGHT && !search_focused) {
                        if (total > 0) {
                            key_nav_active = true;
                            focus_idx = std::min(total - 1, focus_idx + 1);
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_PRIOR) {
                        if (total > 0) {
                            key_nav_active = true;
                            focus_idx = std::max(0, focus_idx - vr * GRID_COLS);
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_NEXT) {
                        if (total > 0) {
                            key_nav_active = true;
                            focus_idx = std::min(total - 1, focus_idx + vr * GRID_COLS);
                            EnsureFocusVisible();
                        }
                    } else if (ev.code == VK_RETURN || (ev.code == VK_SPACE && !search_focused)) {
                        if (since_open < 220ULL) break;
                        if (total > 0) {
                            ToggleFilteredItem(focus_idx);
                            total = static_cast<int>(filtered_indices.size());
                            max_scroll = std::max(0, TotalGridRows() - vr);
                        }
                    } else if (!search_focused) {
                        if (ev.code == 'Q') {
                            if (since_open < 200ULL) break;
                            CloseNow();
                            return;
                        } else if (ev.code == 'Z') {
                            SwitchTab(TabKind::WeaponPassive);
                        } else if (ev.code == 'C') {
                            SwitchTab(TabKind::DormantBuff);
                        } else if (ev.code == 'X') {
                            only_selected = !only_selected;
                            scroll_row = 0;
                            focus_idx = 0;
                            RebuildFiltered();
                        } else if (ev.code == 'F') {
                            HandleSelectAllFiltered();
                        } else if (ev.code == VK_DELETE) {
                            HandleClearTab();
                        }
                    }
                    break;
                }
                case UiEvent::CharInput: {
                    use_gamepad_hints = false;
                    wchar_t ch = static_cast<wchar_t>(ev.code);
                    if (ch >= 0x20 && ch != 0x7F) {
                        if (!search_focused) {
                            if (ch < 0x80) break;
                            SetSearchFocused(true);
                        }
                        if (search_w.size() < 40) {
                            search_w.push_back(ch);
                            RebuildFiltered();
                        }
                    }
                    break;
                }
                case UiEvent::GamepadAction: {
                    use_gamepad_hints = true;
                    key_nav_active = true;
                    SetSearchFocused(false);
                    switch (ev.code) {
                        case GP_CANCEL:
                            CloseNow();
                            return;
                        case GP_UP:
                            if (total > 0) { if (focus_idx >= GRID_COLS) focus_idx -= GRID_COLS; EnsureFocusVisible(); }
                            break;
                        case GP_DOWN:
                            if (total > 0) { focus_idx = std::min(total - 1, focus_idx + GRID_COLS); EnsureFocusVisible(); }
                            break;
                        case GP_LEFT:
                            if (total > 0) { focus_idx = std::max(0, focus_idx - 1); EnsureFocusVisible(); }
                            break;
                        case GP_RIGHT:
                            if (total > 0) { focus_idx = std::min(total - 1, focus_idx + 1); EnsureFocusVisible(); }
                            break;
                        case GP_PAGE_UP:
                            if (total > 0) { focus_idx = std::max(0, focus_idx - vr * GRID_COLS); EnsureFocusVisible(); }
                            break;
                        case GP_PAGE_DOWN:
                            if (total > 0) { focus_idx = std::min(total - 1, focus_idx + vr * GRID_COLS); EnsureFocusVisible(); }
                            break;
                        case GP_CONFIRM:
                            if (total > 0) {
                                ToggleFilteredItem(focus_idx);
                                total = static_cast<int>(filtered_indices.size());
                                max_scroll = std::max(0, TotalGridRows() - vr);
                            }
                            break;
                        case GP_TAB_PREV:
                            SwitchTab(TabKind::WeaponPassive);
                            break;
                        case GP_TAB_NEXT:
                            SwitchTab(TabKind::DormantBuff);
                            break;
                        case GP_FILTER_SEL:
                            only_selected = !only_selected;
                            scroll_row = 0;
                            focus_idx = 0;
                            RebuildFiltered();
                            break;
                        case GP_CLEAR_TAB:
                            HandleClearTab();
                            break;
                        default: break;
                    }
                    break;
                }
            }
        }
    }

    void BuildDrawList(DrawList& dl, FontAtlas& atlas, float sw, float sh) {
        dl.Clear();

        uint64_t now_ms = GetTickCount64();
        float dt = (last_frame_ms > 0 && now_ms >= last_frame_ms)
            ? std::min(0.1f, static_cast<float>(now_ms - last_frame_ms) * 0.001f)
            : (1.0f / 60.0f);
        last_frame_ms = now_ms;
        anim_time += dt;
        open_t = std::min(1.0f, open_t + dt / 0.20f);
        float target_tab = (tab == TabKind::WeaponPassive) ? 0.0f : 1.0f;
        tab_anim_pos += (target_tab - tab_anim_pos) * std::min(1.0f, dt * 14.0f);

        if (!cat.loaded) {
            if (!PullPrebuiltCatalogIfAvailable() && (now_ms - last_cat_retry_ms) > 1000ULL) {
                last_cat_retry_ms = now_ms;
                if (catalog::BuildLiveCatalog(cat, false)) {
                    SyncFromConfig();
                    RebuildFiltered();
                }
            }
        } else {
            auto cur_cfg = GetConfigSnapshot();
            if (cur_cfg.revision != last_synced_cfg_rev) {
                SyncFromConfig();
                RebuildFiltered();
            }
        }

        float alpha = EaseOutCubic(open_t);
        float rise = 10.0f * (1.0f - alpha);
        float s = ComputeUiScale(sw, sh);

        if (g_prewarm_atlas_ready.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(g_prewarm_atlas_mtx);
            if (g_prewarm_atlas_ready.load(std::memory_order_relaxed)) {
                atlas.AdoptPrewarmed(g_prewarm_atlas, s);
                g_prewarm_atlas_ready.store(false, std::memory_order_release);
            }
        }
        atlas.Init(s);

        // Fullscreen atmospheric backdrop dim
        dl.PushRect(0, 0, sw, sh, WithAlpha(CLR_BACKDROP, alpha));

        // Centered misty Nightreign dialog geometry with generous breathing room
        float pw = std::clamp(sw * 0.74f, 1020.0f * s, 1400.0f * s);
        float ph = std::clamp(sh * 0.78f, 640.0f * s, 840.0f * s);
        pw = std::min(pw, sw - 96.0f * s);
        ph = std::min(ph, sh - 88.0f * s);
        float px = std::floor((sw - pw) * 0.5f);
        float py = std::floor((sh - ph) * 0.5f + rise);
        r_panel = {px, py, pw, ph};

        // Feathered misty Nightreign frame (modeled after soft-edged Nightreign dialogs)
        dl.PushMistyDialogFrame(px, py, pw, ph, s, CLR_MIST_FRAME, alpha, 38.0f);

        // Generous inner margins between text/controls and panel border
        float pad_x = std::floor(54.0f * s);
        float pad_top = std::floor(22.0f * s);
        float pad_bot = std::floor(38.0f * s);
        float hdr_h = std::floor(64.0f * s);
        float hdr_y = py + pad_top;
        float hdr_line_y = hdr_y + hdr_h;
        float hdr_cy = hdr_y + hdr_h * 0.50f;

        float lh_body  = atlas.LineHeight(0);
        float lh_small = atlas.LineHeight(2);
        float lh_tab   = atlas.LineHeight(3);

        // ============================================================
        // Header: Centered Tabs [Z] 武器词条  潜在能力 [C] + Right Count & Close [Q]
        // ============================================================
        float tab_w = std::floor(164.0f * s);
        float tab_gap = std::floor(36.0f * s);
        float tabs_total_w = tab_w * 2.0f + tab_gap;
        float tabs_x0 = std::floor(px + (pw - tabs_total_w) * 0.5f);

        r_tab_wep  = {tabs_x0, hdr_y, tab_w, hdr_h};
        r_tab_buff = {tabs_x0 + tab_w + tab_gap, hdr_y, tab_w, hdr_h};

        float active_tab_x = r_tab_wep.x + (r_tab_buff.x - r_tab_wep.x) * tab_anim_pos;
        float mist_w = tab_w + 68.0f * s;
        float mist_h = 56.0f * s;
        dl.PushMist(active_tab_x + (tab_w - mist_w) * 0.5f, hdr_line_y - mist_h + 4.0f * s,
                    mist_w, mist_h, WithAlpha(CLR_MOON_MIST, 0.88f * alpha), 1.3f, true);

        dl.PushHair(px + pad_x * 0.7f, hdr_line_y, pw - pad_x * 1.4f, WithAlpha(CLR_HAIR, alpha), 1.2f);
        dl.PushHair(active_tab_x + 8.0f * s, hdr_line_y - 0.5f, tab_w - 16.0f * s,
                    RgbCol(228, 240, 255, 0.82f * alpha), 1.8f);

        auto draw_tab_label = [&](const Rect& r, const std::wstring& label, float target_idx) {
            float prox = std::clamp(1.0f - std::fabs(tab_anim_pos - target_idx), 0.0f, 1.0f);
            float hov = r.contains(mouse_x, mouse_y) ? 0.55f : 0.0f;
            float k = std::max(prox, hov);
            Color tc = LerpCol(CLR_DIM, CLR_TEXT_BRIGHT, k);
            float tw = atlas.MeasureTextW(label, 3);
            dl.PushTextW(atlas, 3, r.x + (r.w - tw) * 0.5f, hdr_cy - lh_tab * 0.5f, label, WithAlpha(tc, alpha));
        };
        draw_tab_label(r_tab_wep,  L"\u6B66\u5668\u8BCD\u6761", 0.0f); // 武器词条
        draw_tab_label(r_tab_buff, L"\u6F5C\u5728\u80FD\u529B", 1.0f); // 潜在能力

        std::wstring kl = use_gamepad_hints ? L"LB" : L"Z";
        std::wstring kr = use_gamepad_hints ? L"RB" : L"C";
        float kl_w = DrawList::MeasureKeyCapW(atlas, kl, s);
        dl.PushKeyCap(atlas, kl, tabs_x0 - 22.0f * s - kl_w, hdr_cy, s, 0.72f * alpha);
        dl.PushKeyCap(atlas, kr, r_tab_buff.x + r_tab_buff.w + 22.0f * s, hdr_cy, s, 0.72f * alpha);

        // Top-right: Close button ("关闭 [Q]") + selection count
        std::wstring close_lbl = L"\u5173\u95ED"; // 关闭
        std::wstring close_key = use_gamepad_hints ? L"B" : L"Q";
        float close_lbl_w = atlas.MeasureTextW(close_lbl, 2);
        float close_key_w = DrawList::MeasureKeyCapW(atlas, close_key, s);
        float close_h = std::floor(34.0f * s);
        float close_w = std::floor(14.0f * s + close_lbl_w + 8.0f * s + close_key_w + 12.0f * s);
        r_close = {px + pw - pad_x - close_w, hdr_cy - close_h * 0.5f, close_w, close_h};
        {
            bool hov = r_close.contains(mouse_x, mouse_y);
            if (hov) {
                dl.PushRoundRectFilled(r_close.x, r_close.y, r_close.w, r_close.h, WithAlpha(CLR_DANGER_BG, alpha * 0.9f));
                dl.PushRoundRectBorder(r_close.x, r_close.y, r_close.w, r_close.h, WithAlpha(CLR_DANGER, 0.72f * alpha));
            }
            float cx = r_close.x + 14.0f * s;
            dl.PushTextW(atlas, 2, cx, hdr_cy - lh_small * 0.5f, close_lbl,
                         WithAlpha(hov ? CLR_DANGER : CLR_DIM, alpha));
            dl.PushKeyCap(atlas, close_key, cx + close_lbl_w + 8.0f * s, hdr_cy, s, (hov ? 0.95f : 0.65f) * alpha);
        }

        {
            size_t cur_sel = ActiveSelection().size();
            size_t cur_all = ActiveGroups().size();
            wchar_t cbuf[64];
            std::swprintf(cbuf, 64, L"\u5DF2\u9009 %zu / %zu", cur_sel, cur_all);
            std::wstring cs(cbuf);
            float cw = atlas.MeasureTextW(cs, 2);
            dl.PushTextW(atlas, 2, r_close.x - 20.0f * s - cw, hdr_cy - lh_small * 0.5f,
                         cs, WithAlpha(cur_sel > 0 ? CLR_GOLD : CLR_DIM, alpha * 0.92f));
        }

        // ============================================================
        // Toolbar: Search + ☐ 仅看已选 [X] + 全选 [F] + 清空选择 [Del]
        // ============================================================
        float tb_y = hdr_line_y + std::floor(22.0f * s);
        float tb_h = std::floor(40.0f * s);
        float tb_cy = tb_y + tb_h * 0.5f;
        float gap = std::floor(12.0f * s);

        bool clear_armed = (now_ms <= clear_confirm_until_ms);
        std::wstring lbl_only  = L"\u4EC5\u770B\u5DF2\u9009"; // 仅看已选
        std::wstring key_only  = L"X";
        std::wstring lbl_all   = L"\u5168\u9009";             // 全选
        std::wstring key_all   = use_gamepad_hints ? L"" : L"F";
        std::wstring lbl_clr   = clear_armed ? L"\u786E\u8BA4\u6E05\u7A7A?" : L"\u6E05\u7A7A\u9009\u62E9";
        std::wstring key_clr   = use_gamepad_hints ? L"Y" : L"Del";

        auto calc_btn_w = [&](const std::wstring& lbl, const std::wstring& key) -> float {
            float tw = atlas.MeasureTextW(lbl, 0);
            float kw = key.empty() ? 0.0f : (9.0f * s + DrawList::MeasureKeyCapW(atlas, key, s));
            return std::floor(18.0f * s + tw + kw + 16.0f * s);
        };

        float cb_tb_sz = std::floor(17.0f * s);
        float btn_clr_w  = calc_btn_w(lbl_clr, key_clr);
        float btn_all_w  = calc_btn_w(lbl_all, key_all);
        float btn_only_w = std::floor(12.0f * s + cb_tb_sz + 9.0f * s + atlas.MeasureTextW(lbl_only, 0) +
                                      9.0f * s + DrawList::MeasureKeyCapW(atlas, key_only, s) + 12.0f * s);

        r_clear_btn  = {px + pw - pad_x - btn_clr_w, tb_y, btn_clr_w, tb_h};
        r_select_all = {r_clear_btn.x - gap - btn_all_w, tb_y, btn_all_w, tb_h};
        r_only_sel   = {r_select_all.x - gap - btn_only_w, tb_y, btn_only_w, tb_h};
        r_search     = {px + pad_x, tb_y, std::max(180.0f * s, r_only_sel.x - gap * 1.5f - (px + pad_x)), tb_h};
        float xbtn_w = std::floor(34.0f * s);
        r_search_clear = {r_search.x + r_search.w - xbtn_w, r_search.y, xbtn_w, r_search.h};

        bool search_hov = r_search.contains(mouse_x, mouse_y);
        dl.PushRect(r_search.x, r_search.y, r_search.w, r_search.h,
                    WithAlpha(CLR_INPUT_BG, (search_focused ? 1.0f : 0.80f) * alpha));
        dl.PushHair(r_search.x, r_search.y + r_search.h - 1.0f, r_search.w,
                    search_focused
                        ? WithAlpha(CLR_GOLD_BRIGHT, 0.90f * alpha)
                        : WithAlpha(CLR_HAIR, (search_hov ? 1.40f : 0.80f) * alpha),
                    search_focused ? 1.6f : 1.0f);
        dl.PushSearchIcon(r_search.x + 20.0f * s, tb_cy - 1.5f * s, 6.4f * s,
                          WithAlpha((search_focused || search_hov) ? CLR_TEXT_BRIGHT : CLR_DIM, alpha));

        float stx = r_search.x + 40.0f * s;
        float smax_w = r_search.w - 40.0f * s - xbtn_w - 8.0f * s;
        std::wstring ime_comp = search_focused ? ime_host::GetCompose() : std::wstring{};
        float caret_bb_x = stx;
        if (search_w.empty() && ime_comp.empty()) {
            dl.PushTextW(atlas, 0, stx, tb_cy - lh_body * 0.5f,
                         L"\u641C\u7D22\u8BCD\u6761\u540D\u79F0\u6216\u8BF4\u660E...",
                         WithAlpha(CLR_DIM, (search_focused ? 0.50f : 0.76f) * alpha), smax_w);
            if (search_focused && std::fmod(anim_time, 1.0f) < 0.55f) {
                dl.PushRect(stx, tb_cy - 10.0f * s, 1.5f, 20.0f * s, WithAlpha(CLR_TEXT_BRIGHT, alpha));
            }
        } else {
            float used_w = 0.0f;
            if (!search_w.empty()) {
                dl.PushTextW(atlas, 0, stx, tb_cy - lh_body * 0.5f, search_w, WithAlpha(CLR_TEXT_BRIGHT, alpha), smax_w);
                used_w = std::min(smax_w, atlas.MeasureTextW(search_w, 0));
            }
            if (!ime_comp.empty() && used_w + 8.0f * s < smax_w) {
                float rem_w = smax_w - used_w;
                float comp_x = stx + used_w + (used_w > 0.0f ? 2.0f : 0.0f);
                dl.PushTextW(atlas, 0, comp_x, tb_cy - lh_body * 0.5f, ime_comp, WithAlpha(CLR_GOLD_BRIGHT, alpha), rem_w);
                float comp_w = std::min(rem_w, atlas.MeasureTextW(ime_comp, 0));
                dl.PushRect(comp_x, tb_cy + lh_body * 0.42f, comp_w, 1.5f, WithAlpha(CLR_GOLD_BRIGHT, 0.85f * alpha));
                used_w = (comp_x - stx) + comp_w;
            }
            caret_bb_x = stx + used_w + 2.0f;
            if (search_focused && std::fmod(anim_time, 1.0f) < 0.55f) {
                dl.PushRect(caret_bb_x, tb_cy - 10.0f * s, 1.5f, 20.0f * s, WithAlpha(CLR_TEXT_BRIGHT, alpha));
            }
            if (!search_w.empty()) {
                bool clr_hov = r_search_clear.contains(mouse_x, mouse_y);
                dl.PushCross(r_search_clear.x + r_search_clear.w * 0.5f, tb_cy, 4.8f * s, 1.5f,
                             WithAlpha(clr_hov ? CLR_TEXT_BRIGHT : CLR_DIM, alpha));
            }
        }
        if (search_focused) {
            ime_host::UpdateCaretFromBackbuffer(g_game_hwnd, caret_bb_x, r_search.y + 4.0f * s, r_search.h);
        }

        // Toggle: ☐ 仅看已选 [X]
        {
            bool hov = r_only_sel.contains(mouse_x, mouse_y);
            if (hov || only_selected) {
                dl.PushRoundRectFilled(r_only_sel.x, r_only_sel.y, r_only_sel.w, r_only_sel.h,
                                       RgbCol(120, 132, 200, (only_selected ? 0.16f : 0.09f) * alpha));
            }
            float ox = r_only_sel.x + 12.0f * s;
            dl.PushCheckbox(ox, tb_cy - cb_tb_sz * 0.5f, cb_tb_sz, only_selected, hov, alpha);
            ox += cb_tb_sz + 9.0f * s;
            dl.PushTextW(atlas, 0, ox, tb_cy - lh_body * 0.5f,
                         lbl_only, WithAlpha(only_selected ? CLR_GOLD_BRIGHT : (hov ? CLR_TEXT_BRIGHT : CLR_TEXT), alpha));
            ox += atlas.MeasureTextW(lbl_only, 0) + 9.0f * s;
            dl.PushKeyCap(atlas, key_only, ox, tb_cy, s, (hov || only_selected ? 0.92f : 0.62f) * alpha);
        }

        auto draw_action_btn = [&](const Rect& r, const std::wstring& label, const std::wstring& key, bool danger_armed, float seed) {
            bool hov = r.contains(mouse_x, mouse_y);
            if (hov || danger_armed) {
                Color mc = danger_armed ? CLR_DANGER : CLR_VIOLET_MIST;
                dl.PushMist(r.x - 10.0f * s, r.y - 6.0f * s, r.w + 20.0f * s, r.h + 12.0f * s,
                            WithAlpha(mc, (danger_armed ? 0.34f : 0.28f) * alpha), seed, false);
            }
            Color bg = danger_armed ? CLR_DANGER_BG : (hov ? CLR_BTN_BG_HOV : CLR_BTN_BG);
            Color bd = danger_armed ? CLR_DANGER : (hov ? CLR_BTN_BORDER_H : CLR_BTN_BORDER);
            dl.PushRoundRectFilled(r.x, r.y, r.w, r.h, WithAlpha(bg, alpha));
            dl.PushRoundRectBorder(r.x, r.y, r.w, r.h, WithAlpha(bd, alpha));
            if (hov && !danger_armed) {
                dl.PushHair(r.x + 12.0f * s, r.y + r.h - 2.0f, r.w - 24.0f * s,
                            WithAlpha(CLR_GOLD, 0.70f * alpha), 1.4f);
            }
            Color tc = danger_armed ? CLR_DANGER : (hov ? CLR_TEXT_BRIGHT : CLR_TEXT);
            float tw = atlas.MeasureTextW(label, 0);
            float kw = key.empty() ? 0.0f : (9.0f * s + DrawList::MeasureKeyCapW(atlas, key, s));
            float sx = r.x + (r.w - (tw + kw)) * 0.5f;
            float bcy = r.y + r.h * 0.5f;
            dl.PushTextW(atlas, 0, sx, bcy - lh_body * 0.5f, label, WithAlpha(tc, alpha));
            if (!key.empty()) {
                dl.PushKeyCap(atlas, key, sx + tw + 9.0f * s, bcy, s, (hov || danger_armed ? 0.94f : 0.65f) * alpha);
            }
        };

        draw_action_btn(r_select_all, lbl_all, key_all, false, 2.7f);
        draw_action_btn(r_clear_btn,  lbl_clr, key_clr, clear_armed, 4.1f);

        // Soft tapered rule separating toolbar and 3-column grid
        float rule_y = tb_y + tb_h + std::floor(18.0f * s);
        dl.PushHair(px + pad_x, rule_y, pw - 2.0f * pad_x, WithAlpha(CLR_HAIR, 0.72f * alpha), 1.1f);

        // ============================================================
        // 3-Column Multi-Item Grid (no Value/Description columns!)
        // Modeled after 幽影赐福 -> 潜在能力倾向 multi-column diamond layout
        // ============================================================
        float sb_hit_w = std::floor(16.0f * s);
        float grid_x = px + pad_x;
        float grid_y = rule_y + std::floor(18.0f * s);
        float grid_w = pw - 2.0f * pad_x - sb_hit_w - 8.0f * s;
        float grid_h = std::max(160.0f * s, (py + ph - pad_bot) - grid_y);

        col_gap = std::floor(20.0f * s);
        cell_w = std::floor((grid_w - col_gap * static_cast<float>(GRID_COLS - 1)) / static_cast<float>(GRID_COLS));
        row_h = std::floor(44.0f * s);
        visible_rows = std::max(1, static_cast<int>(grid_h / row_h));
        r_grid = {grid_x, grid_y, grid_w, static_cast<float>(visible_rows) * row_h};
        r_scrollbar = {grid_x + grid_w + 8.0f * s, grid_y, sb_hit_w, r_grid.h};

        const auto& groups = ActiveGroups();
        const auto& sel = ActiveSelection();
        int total = static_cast<int>(filtered_indices.size());
        int total_rows = TotalGridRows();
        int max_scroll = std::max(0, total_rows - visible_rows);
        scroll_row = std::clamp(scroll_row, 0, max_scroll);

        if (has_mouse_pos) hover_idx = HitTestGrid(mouse_x, mouse_y);

        if (!cat.loaded) {
            std::wstring msg = L"\u6B63\u5728\u540C\u6B65\u6E38\u620F\u5185\u5B58\u8BCD\u6761\u6570\u636E...";
            float mw = atlas.MeasureTextW(msg, 0);
            dl.PushTextW(atlas, 0, grid_x + (grid_w - mw) * 0.5f, grid_y + 64.0f * s, msg, WithAlpha(CLR_DIM, alpha));
        } else if (total == 0) {
            std::wstring msg = only_selected
                ? L"\u5F53\u524D\u9875\u5C1A\u672A\u52FE\u9009\u4EFB\u4F55\u8BCD\u6761"
                : L"\u6CA1\u6709\u5339\u914D\u7684\u8BCD\u6761";
            float mw = atlas.MeasureTextW(msg, 0);
            dl.PushTextW(atlas, 0, grid_x + (grid_w - mw) * 0.5f, grid_y + 64.0f * s, msg, WithAlpha(CLR_DIM, alpha));
        } else {
            int first_idx = scroll_row * GRID_COLS;
            int end_idx = std::min(total, (scroll_row + visible_rows) * GRID_COLS);

            for (int i = first_idx; i < end_idx; ++i) {
                const auto& g = groups[filtered_indices[static_cast<size_t>(i)]];
                Rect cr = GridCellRect(i);
                float rcy = cr.y + cr.h * 0.5f;
                bool is_sel = (sel.count(g.group_name) > 0);
                bool is_hov = (i == hover_idx);
                bool is_foc = (key_nav_active && i == focus_idx);
                bool is_hot = (is_hov || is_foc);

                // Subtle soft-fading wash for checked items
                if (is_sel) {
                    dl.PushQuad4(cr.x, cr.y + 3.0f * s, cr.w, cr.h - 6.0f * s,
                                 WithAlpha(CLR_CELL_SEL_L, alpha), WithAlpha(CLR_CELL_SEL_R, alpha),
                                 WithAlpha(CLR_CELL_SEL_R, alpha), WithAlpha(CLR_CELL_SEL_L, alpha));
                }

                // Soft violet-indigo left-fading hover/focus highlight bar (matches 幽影赐福 ◆ 终极形态)
                if (is_hot) {
                    Color hl = WithAlpha(CLR_CELL_HOV_L, alpha);
                    Color hr = WithAlpha(CLR_CELL_HOV_R, alpha);
                    dl.PushQuad4(cr.x, cr.y + 2.0f * s, cr.w, cr.h - 4.0f * s, hl, hr, hr, hl);
                    dl.PushRect(cr.x, cr.y + 6.0f * s, 2.5f * s, cr.h - 12.0f * s,
                                WithAlpha(is_sel ? CLR_GOLD_BRIGHT : CLR_VIOLET_MIST, 0.90f * alpha));
                }

                // Nightreign Diamond Marker (◆ glowing gold when selected; clean subtle diamond when unselected)
                float dcx = cr.x + std::floor(18.0f * s);
                if (is_sel) {
                    dl.PushDiamond(dcx, rcy, 8.2f * s, WithAlpha(CLR_GOLD_BRIGHT, 0.28f * alpha));
                    dl.PushDiamond(dcx, rcy, 5.0f * s, WithAlpha(CLR_GOLD_BRIGHT, alpha));
                } else if (is_hot) {
                    dl.PushDiamond(dcx, rcy, 7.6f * s, WithAlpha(CLR_DIAMOND_HOV, 0.28f * alpha));
                    dl.PushDiamond(dcx, rcy, 4.6f * s, WithAlpha(CLR_DIAMOND_HOV, alpha));
                } else {
                    dl.PushDiamondOutline(dcx, rcy, 4.4f * s, 1.25f, WithAlpha(CLR_DIAMOND_IDLE, alpha));
                }

                // Item Name
                float tx = dcx + std::floor(16.0f * s);
                float tmax_w = std::max(40.0f * s, (cr.x + cr.w - 10.0f * s) - tx);
                Color tc = is_sel
                    ? (is_hot ? CLR_GOLD_BRIGHT : CLR_GOLD)
                    : (is_hot ? CLR_TEXT_BRIGHT : CLR_TEXT);
                dl.PushTextUtf8(atlas, 0, tx, rcy - lh_body * 0.5f, g.group_name, WithAlpha(tc, alpha), tmax_w);
            }
        }

        // Slim vertical scrollbar (pale gold thumb)
        if (total_rows > visible_rows && max_scroll > 0) {
            float sx = r_scrollbar.x + std::floor(r_scrollbar.w * 0.5f);
            float sy0 = r_scrollbar.y + 4.0f * s;
            float sh_track = std::max(16.0f, r_scrollbar.h - 8.0f * s);
            dl.PushRect(sx, sy0, 2.5f * s, sh_track, RgbCol(60, 56, 86, 0.58f * alpha));
            float thumb_frac = std::clamp(static_cast<float>(visible_rows) / static_cast<float>(total_rows), 0.06f, 1.0f);
            float thumb_h = std::max(26.0f * s, sh_track * thumb_frac);
            float thumb_y = sy0 + (sh_track - thumb_h) * (static_cast<float>(scroll_row) / static_cast<float>(max_scroll));
            Color tcol = dragging_scrollbar ? CLR_GOLD_BRIGHT : CLR_GOLD;
            dl.PushRect(sx - 0.5f, thumb_y, 3.5f * s, thumb_h, WithAlpha(tcol, 0.88f * alpha));
        }

        // ============================================================
        // Compact Bottom-Right Status Indicator ("已保存" / "已全选")
        // ============================================================
        if (!status_msg.empty() && now_ms <= status_until_ms) {
            float elapsed = static_cast<float>(now_ms - status_started_ms) * 0.001f;
            float rem = static_cast<float>(status_until_ms - now_ms) * 0.001f;
            float ta = EaseOutCubic(elapsed / 0.14f) * std::clamp(rem / 0.35f, 0.0f, 1.0f) * alpha;
            if (ta > 0.01f) {
                float tw = atlas.MeasureTextW(status_msg, 2);
                float tx = px + pw - pad_x - tw;
                float tcy = py + ph - pad_bot * 0.50f;
                float mw = tw + 46.0f * s;
                float mh = 28.0f * s;
                dl.PushMist(tx + tw * 0.5f - mw * 0.5f, tcy - mh * 0.5f, mw, mh,
                            WithAlpha(CLR_VIOLET_MIST, 0.34f * ta), 6.2f, false);
                dl.PushTextW(atlas, 2, tx, tcy - lh_small * 0.5f, status_msg, WithAlpha(CLR_GOLD, 0.94f * ta));
            }
        }

        // ============================================================
        // Floating Hover / Focus Full-Description Window (Untruncated!)
        // ============================================================
        int tip_idx = (hover_idx >= 0 && hover_idx < total)
            ? hover_idx
            : ((key_nav_active && focus_idx >= 0 && focus_idx < total) ? focus_idx : -1);

        if (tip_idx != tip_prev_idx) {
            tip_prev_idx = tip_idx;
            tip_fade_t = (tip_idx >= 0) ? 0.35f : 0.0f; // brisk fade-in when gliding between items
        } else if (tip_idx >= 0) {
            tip_fade_t = std::min(1.0f, tip_fade_t + dt / 0.10f);
        } else {
            tip_fade_t = 0.0f;
        }

        if (tip_idx >= 0 && tip_idx < total && !dragging_scrollbar) {
            const auto& g = groups[filtered_indices[static_cast<size_t>(tip_idx)]];
            bool is_sel = (sel.count(g.group_name) > 0);
            float tk = EaseOutCubic(tip_fade_t) * alpha;

            float tip_w = std::floor(440.0f * s);
            float tip_pad = std::floor(24.0f * s);
            float content_w = tip_w - 2.0f * tip_pad;

            std::wstring status_tag = is_sel ? L"\u5DF2\u9009" : L"\u672A\u9009"; // 已选 / 未选
            float tag_w = atlas.MeasureTextW(status_tag, 2);

            std::wstring title_w = Utf8ToWide(g.group_name);
            auto title_lines = atlas.WrapLinesW(title_w, 3, std::max(120.0f * s, content_w - tag_w - 16.0f * s));
            float title_line_step = lh_tab * 1.18f;
            float title_h = std::max(1.0f, static_cast<float>(title_lines.size())) * title_line_step;

            std::wstring info_w = g.info.empty()
                ? L"\u6682\u65E0\u8BE6\u7EC6\u8BF4\u660E" // 暂无详细说明
                : Utf8ToWide(g.info);
            auto info_lines = atlas.WrapLinesW(info_w, 0, content_w);
            float body_line_step = lh_body * 1.32f;
            float info_h = std::max(1.0f, static_cast<float>(info_lines.size())) * body_line_step;

            std::vector<std::wstring> val_lines;
            float val_h = 0.0f;
            float small_line_step = lh_small * 1.30f;
            if (!g.display_values.empty()) {
                std::wstring val_full = L"\u6570\u503C\uFF1A" + Utf8ToWide(g.display_values); // 数值：...
                val_lines = atlas.WrapLinesW(val_full, 2, content_w);
                val_h = 12.0f * s + static_cast<float>(val_lines.size()) * small_line_step;
            }

            float tip_h = std::floor(tip_pad + title_h + 14.0f * s + info_h + val_h + tip_pad - 4.0f * s);

            // Position neatly beside the target cell (right for col 0/1, left for col 2), clamped on screen
            Rect anchor = GridCellRect(tip_idx);
            int col = tip_idx % GRID_COLS;
            float tx = (col < GRID_COLS - 1)
                ? (anchor.x + anchor.w + 18.0f * s)
                : (anchor.x - tip_w - 18.0f * s);
            if (tx + tip_w > sw - 24.0f * s) tx = anchor.x - tip_w - 18.0f * s;
            if (tx < 24.0f * s) tx = anchor.x + anchor.w + 18.0f * s;
            tx = std::clamp(tx, 20.0f * s, sw - 20.0f * s - tip_w);

            float ty = std::clamp(anchor.y - 16.0f * s, 20.0f * s, sh - 20.0f * s - tip_h);

            dl.PushMistyDialogFrame(tx, ty, tip_w, tip_h, s, CLR_TIP_MIST, tk, 18.0f);

            // Title + right status badge
            float cy_cur = ty + tip_pad;
            Color title_col = is_sel ? CLR_GOLD_BRIGHT : CLR_TEXT_BRIGHT;
            for (size_t li = 0; li < title_lines.size(); ++li) {
                dl.PushTextW(atlas, 3, tx + tip_pad, cy_cur, title_lines[li], WithAlpha(title_col, tk));
                cy_cur += title_line_step;
            }
            dl.PushTextW(atlas, 2, tx + tip_w - tip_pad - tag_w,
                         ty + tip_pad + (lh_tab - lh_small) * 0.5f,
                         status_tag, WithAlpha(is_sel ? CLR_GOLD : CLR_DIM, tk * 0.92f));

            // Tapered divider under title
            dl.PushHair(tx + tip_pad * 0.7f, cy_cur + 2.0f * s, tip_w - tip_pad * 1.4f, WithAlpha(CLR_HAIR, 0.75f * tk), 1.0f);
            cy_cur += 14.0f * s;

            // Full wrapped description (never truncated!)
            Color desc_col = g.info.empty() ? CLR_DIM : CLR_TEXT_SOFT;
            for (const auto& line : info_lines) {
                dl.PushTextW(atlas, 0, tx + tip_pad, cy_cur, line, WithAlpha(desc_col, tk));
                cy_cur += body_line_step;
            }

            // Optional tier / numeric values neatly tucked at the bottom of the hover card
            if (!val_lines.empty()) {
                cy_cur += 12.0f * s;
                for (const auto& line : val_lines) {
                    dl.PushTextW(atlas, 2, tx + tip_pad, cy_cur, line, WithAlpha(CLR_GOLD, tk * 0.92f));
                    cy_cur += small_line_step;
                }
            }
        }

        // ============================================================
        // Native Vanilla Blue Mouse Cursor (always topmost when using mouse)
        // ============================================================
        if (!use_gamepad_hints && has_mouse_pos && mouse_x >= 0.0f && mouse_y >= 0.0f && mouse_x <= sw && mouse_y <= sh) {
            if (g_native_cursor_ready.load(std::memory_order_acquire)) {
                // 1:1 native pixel crispness on 1080p/1440p; gentle scale-up on 4K
                float ck = (s <= 1.45f) ? 1.0f : std::clamp(s * 0.85f, 1.0f, 1.65f);
                dl.PushNativeCursorSprite(mouse_x, mouse_y,
                                          static_cast<float>(g_native_cursor_w) * ck,
                                          static_cast<float>(g_native_cursor_h) * ck,
                                          static_cast<float>(g_native_cursor_hx) * ck,
                                          static_cast<float>(g_native_cursor_hy) * ck,
                                          alpha);
            } else {
                dl.PushMouseCursorFallback(mouse_x, mouse_y, s, alpha);
            }
        }
    }
};

inline OverlayState g_ui;

// ============================================================
// Input Release Guard (Prevents Stuck LMB/Keys in Game & DirectInput)
// Tracks every key/button delivered to the game's WndProc and RawInput.
// While the overlay owns input:
//   - Releases of keys/buttons pressed BEFORE opening still pass through.
//   - On open/close/focus transitions, SyncMouse reconciles stuck WndProc
//     and thread GetKeyboardState mouse-button flags against physical state.
//   - WM_INPUT always calls DefWindowProcW so the kernel RawInput queue stays clean.
// ============================================================
namespace input_guard {

constexpr unsigned kMaxBits = 512;

struct HeldBits {
    std::atomic<uint64_t> w[kMaxBits / 64]{};
    bool Test(unsigned k) const noexcept {
        return k < kMaxBits && ((w[k >> 6].load(std::memory_order_relaxed) >> (k & 63)) & 1ULL) != 0;
    }
    void Set(unsigned k, bool down) noexcept {
        if (k >= kMaxBits) return;
        const uint64_t bit = 1ULL << (k & 63);
        if (down) w[k >> 6].fetch_or(bit, std::memory_order_relaxed);
        else      w[k >> 6].fetch_and(~bit, std::memory_order_relaxed);
    }
    void Clear() noexcept {
        for (auto& x : w) x.store(0, std::memory_order_relaxed);
    }
};

inline HeldBits g_wm_held;
inline HeldBits g_raw_keys;
inline std::atomic<unsigned> g_raw_buttons{0}; // bits 0..4 = L, R, M, X1, X2
inline bool g_was_blocked = false;             // window thread only

// Tracks keys/buttons pressed *while* our UI was open, so a closing key (e.g. Q / ESC / LMB)
// does not leak as "held" into GetAsyncKeyState / GetKeyboardState on the frame after CloseNow().
inline HeldBits g_ui_owned_keys;
inline std::atomic<uint64_t> g_close_drain_until_ms{0};

struct MouseBtnDesc {
    unsigned vk;
    UINT up_msg;
    WORD xbutton;
    WORD mk_bit;
};

inline constexpr MouseBtnDesc kMouseBtns[5] = {
    {VK_LBUTTON,  WM_LBUTTONUP,  0,        MK_LBUTTON},
    {VK_RBUTTON,  WM_RBUTTONUP,  0,        MK_RBUTTON},
    {VK_MBUTTON,  WM_MBUTTONUP,  0,        MK_MBUTTON},
    {VK_XBUTTON1, WM_XBUTTONUP,  XBUTTON1, MK_XBUTTON1},
    {VK_XBUTTON2, WM_XBUTTONUP,  XBUTTON2, MK_XBUTTON2},
};

inline unsigned MessageKey(UINT msg, WPARAM wp, bool& down) noexcept {
    switch (msg) {
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: down = true;  return VK_LBUTTON;
        case WM_LBUTTONUP:                          down = false; return VK_LBUTTON;
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: down = true;  return VK_RBUTTON;
        case WM_RBUTTONUP:                          down = false; return VK_RBUTTON;
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: down = true;  return VK_MBUTTON;
        case WM_MBUTTONUP:                          down = false; return VK_MBUTTON;
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK:
            down = true;
            return GET_XBUTTON_WPARAM(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
        case WM_XBUTTONUP:
            down = false;
            return GET_XBUTTON_WPARAM(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
        case WM_KEYDOWN: case WM_SYSKEYDOWN: down = true;  return static_cast<unsigned>(wp & 0xFF);
        case WM_KEYUP:   case WM_SYSKEYUP:   down = false; return static_cast<unsigned>(wp & 0xFF);
        default: return 0;
    }
}

inline bool PassWhileBlocked(UINT msg, WPARAM wp) noexcept {
    bool down = false;
    const unsigned key = MessageKey(msg, wp, down);
    if (key == 0 || down || !g_wm_held.Test(key)) return false;
    return true;
}

inline void Delivered(UINT msg, WPARAM wp) noexcept {
    bool down = false;
    if (const unsigned key = MessageKey(msg, wp, down)) {
        g_wm_held.Set(key, down);
    } else if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp)) {
        g_wm_held.Clear();
    }
}

inline unsigned RawKeyId(const RAWKEYBOARD& k) noexcept {
    if (k.Flags & RI_KEY_E1) return 0;
    const unsigned code = k.MakeCode;
    if (code == 0 || code >= 0xFF) return 0;
    return code | ((k.Flags & RI_KEY_E0) ? 0x100u : 0u);
}

inline bool FilterRaw(RAWINPUT* in, UINT bytes, bool blocked) noexcept {
    if (!in || bytes < sizeof(RAWINPUTHEADER)) return !blocked;

    if (in->header.dwType == RIM_TYPEKEYBOARD && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD)) {
        const unsigned id = RawKeyId(in->data.keyboard);
        const bool down = (in->data.keyboard.Flags & RI_KEY_BREAK) == 0;
        if (!blocked) {
            if (id) g_raw_keys.Set(id, down);
            return true;
        }
        if (!id || down || !g_raw_keys.Test(id)) return false;
        g_raw_keys.Set(id, false);
        return true;
    }

    if (in->header.dwType == RIM_TYPEMOUSE && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWMOUSE)) {
        RAWMOUSE& m = in->data.mouse;
        const unsigned flags = m.usButtonFlags;
        if (!blocked) {
            unsigned held = g_raw_buttons.load(std::memory_order_relaxed);
            for (unsigned i = 0; i < 5; ++i) {
                if (flags & (1u << (2 * i))) held |= 1u << i;
                if (flags & (2u << (2 * i))) held &= ~(1u << i);
            }
            g_raw_buttons.store(held, std::memory_order_relaxed);
            return true;
        }
        unsigned held = g_raw_buttons.load(std::memory_order_relaxed);
        unsigned keep = 0;
        unsigned released = 0;
        for (unsigned i = 0; i < 5; ++i) {
            if ((flags & (2u << (2 * i))) && (held & (1u << i))) {
                keep |= 2u << (2 * i);
                released |= 1u << i;
            }
        }
        if (!keep) return false;
        g_raw_buttons.store(held & ~released, std::memory_order_relaxed);
        m.usFlags = MOUSE_MOVE_RELATIVE;
        m.lLastX = 0;
        m.lLastY = 0;
        m.ulRawButtons = 0;
        m.usButtonFlags = static_cast<USHORT>(keep);
        m.usButtonData = 0;
        return true;
    }

    return !blocked;
}

} // namespace input_guard

// ============================================================
// Input & Window Hooks
// ============================================================
inline WNDPROC g_orig_wndproc = nullptr;

using FnGetRawInputData      = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using FnGetRawInputBuffer    = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
using FnSetCursorPos         = BOOL(WINAPI*)(int, int);
using FnClipCursor           = BOOL(WINAPI*)(const RECT*);
using FnGetCursorPos         = BOOL(WINAPI*)(LPPOINT);
using FnGetAsyncKeyState     = SHORT(WINAPI*)(int);
using FnGetKeyState          = SHORT(WINAPI*)(int);
using FnGetKeyboardState     = BOOL(WINAPI*)(PBYTE);
using FnTranslateMessage     = BOOL(WINAPI*)(const MSG*);
using FnXInputGetState       = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using FnDIGetDeviceState     = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPVOID);
using FnDIGetDeviceData      = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);

inline FnGetRawInputData      g_origGetRawInputData      = nullptr;
inline FnGetRawInputBuffer    g_origGetRawInputBuffer    = nullptr;
inline FnSetCursorPos         g_origSetCursorPos         = nullptr;
inline FnClipCursor           g_origClipCursor           = nullptr;
inline FnGetCursorPos         g_origGetCursorPos         = nullptr;
inline FnGetCursorPos         g_origGetPhysicalCursorPos = nullptr;
inline FnGetAsyncKeyState     g_origGetAsyncKeyState     = nullptr;
inline FnGetKeyState          g_origGetKeyState          = nullptr;
inline FnGetKeyboardState     g_origGetKeyboardState     = nullptr;
inline FnTranslateMessage     g_origTranslateMessage     = nullptr;
inline FnXInputGetState       g_origXInput14             = nullptr;
inline FnXInputGetState       g_origXInput13             = nullptr;
inline FnDIGetDeviceState     g_origDIGetDeviceState     = nullptr;
inline FnDIGetDeviceData      g_origDIGetDeviceData      = nullptr;
inline std::atomic<bool>      g_dinput_hooked{false};

inline std::atomic<bool>      g_cursor_held{false};
inline std::atomic<int64_t>   g_held_cursor_packed{0};

inline SHORT ReadRawAsyncKey(int vk) noexcept {
    return g_origGetAsyncKeyState ? g_origGetAsyncKeyState(vk) : GetAsyncKeyState(vk);
}

inline bool IsMouseBtnPhysicallyDown(unsigned vk, bool swapped) noexcept {
    if (swapped && vk == VK_LBUTTON) vk = VK_RBUTTON;
    else if (swapped && vk == VK_RBUTTON) vk = VK_LBUTTON;
    return (ReadRawAsyncKey(static_cast<int>(vk)) & 0x8000) != 0;
}

inline bool ReadLiveCursorScreen(POINT& pt) noexcept {
    return (g_origGetCursorPos ? g_origGetCursorPos(&pt) : GetCursorPos(&pt)) != FALSE;
}

inline void SyncMouseToGame(HWND h, bool focus_lost) noexcept {
    const bool swapped = (GetSystemMetrics(SM_SWAPBUTTON) != 0);
    unsigned down = 0;
    for (unsigned i = 0; i < 5; ++i) {
        if (IsMouseBtnPhysicallyDown(input_guard::kMouseBtns[i].vk, swapped)) down |= 1u << i;
    }

    POINT pt{};
    LPARAM lpt = 0;
    if (ReadLiveCursorScreen(pt) && ScreenToClient(h, &pt)) {
        lpt = MAKELPARAM(static_cast<short>(pt.x), static_cast<short>(pt.y));
    }

    for (unsigned i = 0; i < 5; ++i) {
        const auto& b = input_guard::kMouseBtns[i];
        if (!input_guard::g_wm_held.Test(b.vk) || (!focus_lost && ((down >> i) & 1u))) continue;
        WPARAM wp = 0;
        for (unsigned j = 0; j < 5; ++j) {
            if (j != i && ((down >> j) & 1u)) wp |= input_guard::kMouseBtns[j].mk_bit;
        }
        if (ReadRawAsyncKey(VK_SHIFT) & 0x8000)   wp |= MK_SHIFT;
        if (ReadRawAsyncKey(VK_CONTROL) & 0x8000) wp |= MK_CONTROL;
        if (b.xbutton) wp |= static_cast<WPARAM>(b.xbutton) << 16;

        input_guard::g_wm_held.Set(b.vk, false);
        if (g_orig_wndproc) {
            input_guard::Delivered(b.up_msg, wp);
            CallWindowProcW(g_orig_wndproc, h, b.up_msg, wp, lpt);
        }
    }

    if (!focus_lost) {
        BYTE keys[256]{};
        BOOL ok = g_origGetKeyboardState ? g_origGetKeyboardState(keys) : GetKeyboardState(keys);
        if (ok) {
            bool changed = false;
            for (unsigned i = 0; i < 5; ++i) {
                unsigned vk = input_guard::kMouseBtns[i].vk;
                if ((keys[vk] & 0x80) && !((down >> i) & 1u)) {
                    keys[vk] &= 0x7F;
                    changed = true;
                }
            }
            if (changed) SetKeyboardState(keys);
        }
    }
}

inline void ScaleClientToBackbuffer(HWND hwnd, float& x, float& y) {
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) return;
    float cw = static_cast<float>(rc.right - rc.left);
    float ch = static_cast<float>(rc.bottom - rc.top);
    uint32_t bw = g_bb_width.load(std::memory_order_relaxed);
    uint32_t bh = g_bb_height.load(std::memory_order_relaxed);
    if (cw > 1.0f && ch > 1.0f && bw > 0 && bh > 0) {
        x = x * (static_cast<float>(bw) / cw);
        y = y * (static_cast<float>(bh) / ch);
    }
}

// ============================================================
// DX12 Renderer (Isolated per-frame resources, zero-conflict)
// ============================================================
using FnExecuteCommandLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
inline FnExecuteCommandLists g_origExecuteCommandLists = nullptr;

struct D3D12Renderer {
    static constexpr uint32_t MAX_FRAMES = 8;
    static constexpr uint32_t MAX_VERTS  = 98304;

    ID3D12Device*              device = nullptr;
    IDXGISwapChain3*           swapchain = nullptr;
    ID3D12CommandQueue*        queue = nullptr;
    HWND                       hwnd = nullptr;
    DXGI_FORMAT                rt_format = DXGI_FORMAT_UNKNOWN;
    uint32_t                   buffer_count = 0;

    ID3D12RootSignature*       root_sig = nullptr;
    ID3D12PipelineState*       pso = nullptr;
    ID3D12DescriptorHeap*      rtv_heap = nullptr;
    ID3D12DescriptorHeap*      srv_heap = nullptr;
    uint32_t                   rtv_inc = 0;

    ID3D12Resource*            backbuffers[MAX_FRAMES]{};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handles[MAX_FRAMES]{};
    ID3D12CommandAllocator*    allocators[MAX_FRAMES]{};
    uint64_t                   frame_fence_vals[MAX_FRAMES]{};
    ID3D12GraphicsCommandList* cmd_list = nullptr;

    ID3D12Resource*            vb_res = nullptr;
    UiVertex*                  vb_mapped = nullptr;
    ID3D12Resource*            atlas_tex = nullptr;
    ID3D12Resource*            atlas_upload = nullptr;
    uint8_t*                   atlas_upload_mapped = nullptr;
    bool                       atlas_in_srv_state = false;

    ID3D12Resource*            cursor_tex = nullptr;
    ID3D12Resource*            cursor_upload = nullptr;
    uint32_t                   cursor_row_pitch = 256;
    uint32_t                   cursor_w = 32;
    uint32_t                   cursor_h = 32;
    bool                       cursor_needs_upload = false;

    ID3D12Fence*               fence = nullptr;
    HANDLE                     fence_event = nullptr;
    uint64_t                   fence_counter = 0;

    FontAtlas                  atlas;
    DrawList                   draw_list;
    bool                       ready = false;

    void WaitGpuIdle() {
        if (!queue || !fence || !fence_event) return;
        uint64_t val = ++fence_counter;
        if (SUCCEEDED(queue->Signal(fence, val))) {
            if (fence->GetCompletedValue() < val) {
                fence->SetEventOnCompletion(val, fence_event);
                WaitForSingleObject(fence_event, 2000);
            }
        }
    }

    void ReleaseBackbuffers() {
        WaitGpuIdle();
        for (uint32_t i = 0; i < MAX_FRAMES; ++i) {
            if (backbuffers[i]) {
                backbuffers[i]->Release();
                backbuffers[i] = nullptr;
            }
        }
        buffer_count = 0;
    }

    void Shutdown() {
        ReleaseBackbuffers();
        if (vb_res) { vb_res->Unmap(0, nullptr); vb_res->Release(); vb_res = nullptr; vb_mapped = nullptr; }
        if (atlas_upload) { atlas_upload->Unmap(0, nullptr); atlas_upload->Release(); atlas_upload = nullptr; atlas_upload_mapped = nullptr; }
        if (atlas_tex) { atlas_tex->Release(); atlas_tex = nullptr; }
        if (cursor_upload) { cursor_upload->Release(); cursor_upload = nullptr; }
        if (cursor_tex) { cursor_tex->Release(); cursor_tex = nullptr; }
        cursor_needs_upload = false;
        g_native_cursor_ready.store(false, std::memory_order_release);
        if (cmd_list) { cmd_list->Release(); cmd_list = nullptr; }
        for (uint32_t i = 0; i < MAX_FRAMES; ++i) {
            if (allocators[i]) { allocators[i]->Release(); allocators[i] = nullptr; }
            frame_fence_vals[i] = 0;
        }
        if (rtv_heap) { rtv_heap->Release(); rtv_heap = nullptr; }
        if (srv_heap) { srv_heap->Release(); srv_heap = nullptr; }
        if (pso) { pso->Release(); pso = nullptr; }
        if (root_sig) { root_sig->Release(); root_sig = nullptr; }
        if (fence) { fence->Release(); fence = nullptr; }
        if (fence_event) { CloseHandle(fence_event); fence_event = nullptr; }
        if (device) { device->Release(); device = nullptr; }
        swapchain = nullptr;
        queue = nullptr;
        rt_format = DXGI_FORMAT_UNKNOWN;
        atlas_in_srv_state = false;
        ready = false;
    }

    bool CreatePipeline(DXGI_FORMAT fmt) {
        if (pso && rt_format == fmt) return true;
        if (pso) { pso->Release(); pso = nullptr; }

        ID3DBlob* vs_blob = nullptr;
        ID3DBlob* ps_blob = nullptr;
        if (!CompileUiShaders(&vs_blob, &ps_blob)) return false;

        HRESULT hr = S_OK;
        ID3DBlob* err_blob = nullptr;

        if (!root_sig) {
            HMODULE hd3d12 = GetModuleHandleW(L"d3d12.dll");
            auto fnSerRoot = hd3d12
                ? reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(hd3d12, "D3D12SerializeRootSignature"))
                : nullptr;
            if (!fnSerRoot) {
                vs_blob->Release(); ps_blob->Release();
                return false;
            }

            D3D12_DESCRIPTOR_RANGE srv_range{};
            srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srv_range.NumDescriptors = 2;
            srv_range.BaseShaderRegister = 0;
            srv_range.RegisterSpace = 0;
            srv_range.OffsetInDescriptorsFromTableStart = 0;

            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[0].Constants.ShaderRegister = 0;
            params[0].Constants.RegisterSpace = 0;
            params[0].Constants.Num32BitValues = 8;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].DescriptorTable.NumDescriptorRanges = 1;
            params[1].DescriptorTable.pDescriptorRanges = &srv_range;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC samp{};
            samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samp.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            samp.ShaderRegister = 0;
            samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_ROOT_SIGNATURE_DESC rs_desc{};
            rs_desc.NumParameters = 2;
            rs_desc.pParameters = params;
            rs_desc.NumStaticSamplers = 1;
            rs_desc.pStaticSamplers = &samp;
            rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

            ID3DBlob* rs_blob = nullptr;
            hr = fnSerRoot(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &rs_blob, &err_blob);
            if (err_blob) { err_blob->Release(); err_blob = nullptr; }
            if (FAILED(hr) || !rs_blob) {
                vs_blob->Release(); ps_blob->Release();
                return false;
            }
            hr = device->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(), IID_PPV_ARGS(&root_sig));
            rs_blob->Release();
            if (FAILED(hr)) {
                vs_blob->Release(); ps_blob->Release();
                return false;
            }
        }

        D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 8,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT,          0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT,       0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso_desc{};
        pso_desc.pRootSignature = root_sig;
        pso_desc.VS = { vs_blob->GetBufferPointer(), vs_blob->GetBufferSize() };
        pso_desc.PS = { ps_blob->GetBufferPointer(), ps_blob->GetBufferSize() };
        pso_desc.InputLayout = { layout, 5 };
        pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso_desc.NumRenderTargets = 1;
        pso_desc.RTVFormats[0] = fmt;
        pso_desc.SampleDesc.Count = 1;
        pso_desc.SampleMask = UINT_MAX;

        pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso_desc.RasterizerState.DepthClipEnable = FALSE;

        pso_desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        pso_desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        pso_desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        pso_desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        pso_desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        pso_desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        pso_desc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        pso_desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

        hr = device->CreateGraphicsPipelineState(&pso_desc, IID_PPV_ARGS(&pso));
        vs_blob->Release();
        ps_blob->Release();
        if (FAILED(hr)) {
            Log("[Overlay:DX12] CreateGraphicsPipelineState failed (hr=0x%08X, fmt=%d)", hr, static_cast<int>(fmt));
            return false;
        }
        rt_format = fmt;
        return true;
    }

    bool RefreshBackbuffers() {
        ReleaseBackbuffers();
        if (!swapchain || !device || !rtv_heap) return false;

        DXGI_SWAP_CHAIN_DESC sc_desc{};
        if (FAILED(swapchain->GetDesc(&sc_desc))) return false;
        hwnd = sc_desc.OutputWindow;
        buffer_count = std::min<uint32_t>(sc_desc.BufferCount, MAX_FRAMES);
        if (buffer_count == 0) return false;

        D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap->GetCPUDescriptorHandleForHeapStart();
        DXGI_FORMAT bb_fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
        for (uint32_t i = 0; i < buffer_count; ++i) {
            if (FAILED(swapchain->GetBuffer(i, IID_PPV_ARGS(&backbuffers[i])))) {
                ReleaseBackbuffers();
                return false;
            }
            D3D12_RESOURCE_DESC rd = backbuffers[i]->GetDesc();
            if (i == 0) bb_fmt = rd.Format;
            device->CreateRenderTargetView(backbuffers[i], nullptr, h);
            rtv_handles[i] = h;
            h.ptr += rtv_inc;
        }

        return CreatePipeline(bb_fmt);
    }

    bool EnsureInitialized(IDXGISwapChain3* sc, ID3D12CommandQueue* q) {
        if (!sc || !q) return false;
        if (ready && swapchain == sc && queue == q && buffer_count > 0) return true;

        if (ready && (swapchain != sc || queue != q)) {
            Shutdown();
        }
        if (ready && buffer_count == 0) {
            return RefreshBackbuffers();
        }

        LARGE_INTEGER t0{}, t1{}, freq{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);

        ID3D12Device* dev = nullptr;
        if (FAILED(sc->GetDevice(IID_PPV_ARGS(&dev))) || !dev) return false;
        device = dev;
        swapchain = sc;
        queue = q;

        D3D12_DESCRIPTOR_HEAP_DESC rtv_desc{};
        rtv_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtv_desc.NumDescriptors = MAX_FRAMES;
        if (FAILED(device->CreateDescriptorHeap(&rtv_desc, IID_PPV_ARGS(&rtv_heap)))) { Shutdown(); return false; }
        rtv_inc = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC srv_desc{};
        srv_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srv_desc.NumDescriptors = 2;
        srv_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(device->CreateDescriptorHeap(&srv_desc, IID_PPV_ARGS(&srv_heap)))) { Shutdown(); return false; }

        for (uint32_t i = 0; i < MAX_FRAMES; ++i) {
            if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators[i])))) {
                Shutdown(); return false;
            }
        }
        if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[0], nullptr, IID_PPV_ARGS(&cmd_list)))) {
            Shutdown(); return false;
        }
        cmd_list->Close();

        if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) { Shutdown(); return false; }
        fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!fence_event) { Shutdown(); return false; }

        {
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width = static_cast<UINT64>(MAX_VERTS) * sizeof(UiVertex);
            rd.Height = 1;
            rd.DepthOrArraySize = 1;
            rd.MipLevels = 1;
            rd.SampleDesc.Count = 1;
            rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                       D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&vb_res)))) {
                Shutdown(); return false;
            }
            D3D12_RANGE rr{0, 0};
            if (FAILED(vb_res->Map(0, &rr, reinterpret_cast<void**>(&vb_mapped)))) {
                Shutdown(); return false;
            }
        }

        {
            D3D12_HEAP_PROPERTIES hp_def{};
            hp_def.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC td{};
            td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            td.Width = FontAtlas::ATLAS_W;
            td.Height = FontAtlas::ATLAS_H;
            td.DepthOrArraySize = 1;
            td.MipLevels = 1;
            td.Format = DXGI_FORMAT_R8_UNORM;
            td.SampleDesc.Count = 1;
            if (FAILED(device->CreateCommittedResource(&hp_def, D3D12_HEAP_FLAG_NONE, &td,
                                                       D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&atlas_tex)))) {
                Shutdown(); return false;
            }
            atlas_in_srv_state = false;

            D3D12_HEAP_PROPERTIES hp_up{};
            hp_up.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC ud{};
            ud.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            ud.Width = static_cast<UINT64>(FontAtlas::ATLAS_W) * FontAtlas::ATLAS_H;
            ud.Height = 1;
            ud.DepthOrArraySize = 1;
            ud.MipLevels = 1;
            ud.SampleDesc.Count = 1;
            ud.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(&hp_up, D3D12_HEAP_FLAG_NONE, &ud,
                                                       D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&atlas_upload)))) {
                Shutdown(); return false;
            }
            D3D12_RANGE rr{0, 0};
            if (FAILED(atlas_upload->Map(0, &rr, reinterpret_cast<void**>(&atlas_upload_mapped)))) {
                Shutdown(); return false;
            }

            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
            sd.Format = DXGI_FORMAT_R8_UNORM;
            sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            sd.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(atlas_tex, &sd, srv_heap->GetCPUDescriptorHandleForHeapStart());

            // Slot 1: Native host game blue cursor texture (loaded dynamically from host PE resources)
            std::vector<uint8_t> cur_rgba;
            int cw = 1, ch = 1, chx = 0, chy = 0;
            bool has_native_cur = LoadHostCursorRgba(cur_rgba, cw, ch, chx, chy);
            if (!has_native_cur) {
                cur_rgba.assign(4, 0);
                cw = 1; ch = 1; chx = 0; chy = 0;
            }
            cursor_w = static_cast<uint32_t>(cw);
            cursor_h = static_cast<uint32_t>(ch);
            cursor_row_pitch = (cursor_w * 4u + 255u) & ~255u;

            D3D12_RESOURCE_DESC ctd{};
            ctd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            ctd.Width = cursor_w;
            ctd.Height = cursor_h;
            ctd.DepthOrArraySize = 1;
            ctd.MipLevels = 1;
            ctd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            ctd.SampleDesc.Count = 1;
            if (SUCCEEDED(device->CreateCommittedResource(&hp_def, D3D12_HEAP_FLAG_NONE, &ctd,
                                                          D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&cursor_tex)))) {
                D3D12_RESOURCE_DESC cud{};
                cud.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                cud.Width = static_cast<UINT64>(cursor_row_pitch) * cursor_h;
                cud.Height = 1;
                cud.DepthOrArraySize = 1;
                cud.MipLevels = 1;
                cud.SampleDesc.Count = 1;
                cud.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                if (SUCCEEDED(device->CreateCommittedResource(&hp_up, D3D12_HEAP_FLAG_NONE, &cud,
                                                              D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&cursor_upload)))) {
                    uint8_t* mapped = nullptr;
                    D3D12_RANGE rr_cur{0, 0};
                    if (SUCCEEDED(cursor_upload->Map(0, &rr_cur, reinterpret_cast<void**>(&mapped))) && mapped) {
                        std::memset(mapped, 0, static_cast<size_t>(cursor_row_pitch) * cursor_h);
                        for (uint32_t y = 0; y < cursor_h; ++y) {
                            std::memcpy(mapped + static_cast<size_t>(y) * cursor_row_pitch,
                                        cur_rgba.data() + static_cast<size_t>(y) * cursor_w * 4,
                                        static_cast<size_t>(cursor_w) * 4);
                        }
                        cursor_upload->Unmap(0, nullptr);
                        cursor_needs_upload = true;

                        D3D12_CPU_DESCRIPTOR_HANDLE srv1 = srv_heap->GetCPUDescriptorHandleForHeapStart();
                        srv1.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                        D3D12_SHADER_RESOURCE_VIEW_DESC csd{};
                        csd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                        csd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                        csd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                        csd.Texture2D.MipLevels = 1;
                        device->CreateShaderResourceView(cursor_tex, &csd, srv1);

                        if (has_native_cur) {
                            g_native_cursor_w = cw;
                            g_native_cursor_h = ch;
                            g_native_cursor_hx = chx;
                            g_native_cursor_hy = chy;
                            g_native_cursor_ready.store(true, std::memory_order_release);
                            Log("[Overlay:Cursor] Loaded native host cursor (%dx%d, hotspot=%d,%d).", cw, ch, chx, chy);
                        }
                    }
                }
            }
        }

        if (!RefreshBackbuffers()) {
            Shutdown();
            return false;
        }

        QueryPerformanceCounter(&t1);
        double ms = freq.QuadPart > 0
            ? (static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart))
            : 0.0;
        ready = true;
        Log("[Overlay:DX12] Renderer initialized in %.1f ms (buffers=%u, fmt=%d, hwnd=%p).",
            ms, buffer_count, static_cast<int>(rt_format), hwnd);
        return true;
    }

    void RenderFrame(IDXGISwapChain3* sc, ID3D12CommandQueue* q) {
        if (!EnsureInitialized(sc, q)) return;

        uint32_t fi = sc->GetCurrentBackBufferIndex();
        if (fi >= buffer_count || !backbuffers[fi]) return;

        if (frame_fence_vals[fi] != 0 && fence->GetCompletedValue() < frame_fence_vals[fi]) {
            fence->SetEventOnCompletion(frame_fence_vals[fi], fence_event);
            WaitForSingleObject(fence_event, 1000);
        }

        D3D12_RESOURCE_DESC bb_desc = backbuffers[fi]->GetDesc();
        float sw = static_cast<float>(bb_desc.Width);
        float sh = static_cast<float>(bb_desc.Height);
        if (sw < 64.0f || sh < 64.0f) return;
        g_bb_width.store(static_cast<uint32_t>(bb_desc.Width), std::memory_order_relaxed);
        g_bb_height.store(static_cast<uint32_t>(bb_desc.Height), std::memory_order_relaxed);

        // Read true OS cursor directly via original GetCursorPos (bypasses our game-cursor hold)
        if (hwnd) {
            POINT pt{};
            if (ReadLiveCursorScreen(pt) && ScreenToClient(hwnd, &pt)) {
                float mx = static_cast<float>(pt.x);
                float my = static_cast<float>(pt.y);
                ScaleClientToBackbuffer(hwnd, mx, my);
                g_ui.SyncLiveMousePos(mx, my);
            }
        }

        g_ui.ProcessEvents();
        if (!g_ui.open.load(std::memory_order_relaxed)) return;
        g_ui.BuildDrawList(draw_list, atlas, sw, sh);

        const auto& verts = draw_list.Vertices();
        if (verts.empty()) return;
        uint32_t vcount = std::min<uint32_t>(static_cast<uint32_t>(verts.size()), MAX_VERTS);
        std::memcpy(vb_mapped, verts.data(), static_cast<size_t>(vcount) * sizeof(UiVertex));

        allocators[fi]->Reset();
        cmd_list->Reset(allocators[fi], pso);

        if (cursor_needs_upload && cursor_tex && cursor_upload) {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = cursor_tex;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = 0;

            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = cursor_upload;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = 0;
            src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            src.PlacedFootprint.Footprint.Width = cursor_w;
            src.PlacedFootprint.Footprint.Height = cursor_h;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = cursor_row_pitch;

            cmd_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = cursor_tex;
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            cmd_list->ResourceBarrier(1, &b);
            cursor_needs_upload = false;
        }

        if (atlas.IsDirty()) {
            if (atlas_in_srv_state) {
                D3D12_RESOURCE_BARRIER b{};
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                b.Transition.pResource = atlas_tex;
                b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
                cmd_list->ResourceBarrier(1, &b);
            }
            std::memcpy(atlas_upload_mapped, atlas.Data(), static_cast<size_t>(FontAtlas::ATLAS_W) * FontAtlas::ATLAS_H);
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = atlas_tex;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = 0;

            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = atlas_upload;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = 0;
            src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UNORM;
            src.PlacedFootprint.Footprint.Width = FontAtlas::ATLAS_W;
            src.PlacedFootprint.Footprint.Height = FontAtlas::ATLAS_H;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = FontAtlas::ATLAS_W;

            cmd_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = atlas_tex;
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            cmd_list->ResourceBarrier(1, &b);
            atlas_in_srv_state = true;
            atlas.ClearDirty();
        }

        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = backbuffers[fi];
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            cmd_list->ResourceBarrier(1, &b);
        }

        D3D12_VIEWPORT vp{0.0f, 0.0f, sw, sh, 0.0f, 1.0f};
        D3D12_RECT scissor{0, 0, static_cast<LONG>(bb_desc.Width), static_cast<LONG>(bb_desc.Height)};
        cmd_list->RSSetViewports(1, &vp);
        cmd_list->RSSetScissorRects(1, &scissor);
        cmd_list->OMSetRenderTargets(1, &rtv_handles[fi], FALSE, nullptr);

        ID3D12DescriptorHeap* heaps[] = { srv_heap };
        cmd_list->SetDescriptorHeaps(1, heaps);
        cmd_list->SetGraphicsRootSignature(root_sig);

        bool is_scrgb = (rt_format == DXGI_FORMAT_R16G16B16A16_FLOAT);
        float cb[8] = {
            2.0f / sw, 2.0f / sh, is_scrgb ? 2.5f : 1.0f, is_scrgb ? 1.0f : 0.0f,
            g_ui.anim_time, 0.0f, 0.0f, 0.0f
        };
        cmd_list->SetGraphicsRoot32BitConstants(0, 8, cb, 0);
        cmd_list->SetGraphicsRootDescriptorTable(1, srv_heap->GetGPUDescriptorHandleForHeapStart());

        D3D12_VERTEX_BUFFER_VIEW vbv{};
        vbv.BufferLocation = vb_res->GetGPUVirtualAddress();
        vbv.SizeInBytes = vcount * sizeof(UiVertex);
        vbv.StrideInBytes = sizeof(UiVertex);
        cmd_list->IASetVertexBuffers(0, 1, &vbv);
        cmd_list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd_list->DrawInstanced(vcount, 1, 0, 0);

        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = backbuffers[fi];
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
            cmd_list->ResourceBarrier(1, &b);
        }

        cmd_list->Close();
        ID3D12CommandList* lists[] = { cmd_list };
        if (g_origExecuteCommandLists) {
            g_origExecuteCommandLists(q, 1, lists);
        } else {
            q->ExecuteCommandLists(1, lists);
        }

        uint64_t sig = ++fence_counter;
        if (SUCCEEDED(q->Signal(fence, sig))) {
            frame_fence_vals[fi] = sig;
        }
    }
};

inline D3D12Renderer g_renderer;
inline std::mutex g_render_mtx;
inline std::mutex g_queue_map_mtx;
inline std::unordered_map<ID3D12Device*, ID3D12CommandQueue*> g_device_queues;

// ============================================================
// Gamepad & Win32 Input Hook Implementations
// ============================================================
inline void PollGamepadState(const XINPUT_STATE& st) {
    WORD btn = st.Gamepad.wButtons;
    if (GetTickCount64() - g_ui.opened_at_ms < 220ULL) {
        g_ui.prev_pad_buttons = btn;
        return;
    }
    WORD pressed = btn & static_cast<WORD>(~g_ui.prev_pad_buttons);
    g_ui.prev_pad_buttons = btn;

    if (pressed & XINPUT_GAMEPAD_A)              g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_CONFIRM});
    if (pressed & XINPUT_GAMEPAD_B)              g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_CANCEL});
    if (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER)  g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_TAB_PREV});
    if (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER) g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_TAB_NEXT});
    if (pressed & XINPUT_GAMEPAD_X)              g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_FILTER_SEL});
    if (pressed & XINPUT_GAMEPAD_Y)              g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_CLEAR_TAB});

    static bool prev_lt = false, prev_rt = false;
    bool cur_lt = st.Gamepad.bLeftTrigger > 120;
    bool cur_rt = st.Gamepad.bRightTrigger > 120;
    if (cur_lt && !prev_lt) g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_PAGE_UP});
    if (cur_rt && !prev_rt) g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, GP_PAGE_DOWN});
    prev_lt = cur_lt;
    prev_rt = cur_rt;

    int dir = 0;
    if ((btn & XINPUT_GAMEPAD_DPAD_UP) || st.Gamepad.sThumbLY > 16000)         dir = 1;
    else if ((btn & XINPUT_GAMEPAD_DPAD_DOWN) || st.Gamepad.sThumbLY < -16000) dir = 2;
    else if ((btn & XINPUT_GAMEPAD_DPAD_LEFT) || st.Gamepad.sThumbLX < -16000) dir = 3;
    else if ((btn & XINPUT_GAMEPAD_DPAD_RIGHT) || st.Gamepad.sThumbLX > 16000) dir = 4;

    auto dir_act = [](int d) -> uint32_t {
        if (d == 1) return GP_UP;
        if (d == 2) return GP_DOWN;
        if (d == 3) return GP_LEFT;
        return GP_RIGHT;
    };

    uint64_t now = GetTickCount64();
    if (dir == 0) {
        g_ui.repeat_dir = 0;
    } else if (dir != g_ui.repeat_dir) {
        g_ui.repeat_dir = dir;
        g_ui.repeat_next_ms = now + 300ULL;
        g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, dir_act(dir)});
    } else if (now >= g_ui.repeat_next_ms) {
        g_ui.repeat_next_ms = now + 80ULL;
        g_ui.PushEvent({UiEvent::GamepadAction, 0, 0, 0, dir_act(dir)});
    }
}

inline uint64_t g_last_pad_poll_ms = 0;

inline DWORD WINAPI Hook_XInput14(DWORD idx, XINPUT_STATE* st) {
    DWORD r = g_origXInput14(idx, st);
    if (r == ERROR_SUCCESS && st && g_ui.open.load(std::memory_order_relaxed)) {
        if (idx == 0) {
            g_last_pad_poll_ms = GetTickCount64();
            PollGamepadState(*st);
        }
        DWORD pkt = st->dwPacketNumber;
        std::memset(st, 0, sizeof(*st));
        st->dwPacketNumber = pkt;
    }
    return r;
}

inline DWORD WINAPI Hook_XInput13(DWORD idx, XINPUT_STATE* st) {
    DWORD r = g_origXInput13(idx, st);
    if (r == ERROR_SUCCESS && st && g_ui.open.load(std::memory_order_relaxed)) {
        if (idx == 0) {
            g_last_pad_poll_ms = GetTickCount64();
            PollGamepadState(*st);
        }
        DWORD pkt = st->dwPacketNumber;
        std::memset(st, 0, sizeof(*st));
        st->dwPacketNumber = pkt;
    }
    return r;
}

inline void FallbackPollGamepadIfNeeded() {
    uint64_t now = GetTickCount64();
    if (now - g_last_pad_poll_ms < 25ULL) return;
    XINPUT_STATE st{};
    if (g_origXInput14) {
        if (g_origXInput14(0, &st) == ERROR_SUCCESS) {
            g_last_pad_poll_ms = now;
            PollGamepadState(st);
            return;
        }
    }
    if (g_origXInput13) {
        if (g_origXInput13(0, &st) == ERROR_SUCCESS) {
            g_last_pad_poll_ms = now;
            PollGamepadState(st);
            return;
        }
    }
}

inline UINT WINAPI Hook_GetRawInputData(HRAWINPUT hRaw, UINT cmd, LPVOID pData, PUINT pcbSize, UINT cbHeader) {
    const UINT res = g_origGetRawInputData(hRaw, cmd, pData, pcbSize, cbHeader);
    if (res == static_cast<UINT>(-1) || cmd != RID_INPUT || !pData) return res;
    const bool blocked = g_ui.open.load(std::memory_order_relaxed);
    if (res >= sizeof(RAWINPUTHEADER) && input_guard::FilterRaw(reinterpret_cast<RAWINPUT*>(pData), res, blocked)) {
        return res;
    }
    if (blocked) {
        if (res > 0) std::memset(pData, 0, res);
        if (pcbSize) *pcbSize = 0;
        return 0;
    }
    return res;
}

inline UINT WINAPI Hook_GetRawInputBuffer(PRAWINPUT pData, PUINT pcbSize, UINT cbHeader) {
    const UINT cap = pcbSize ? *pcbSize : 0;
    const UINT res = g_origGetRawInputBuffer(pData, pcbSize, cbHeader);
    if (res == static_cast<UINT>(-1) || res == 0 || !pData) return res;

    const bool blocked = g_ui.open.load(std::memory_order_relaxed);
    UINT in_off = 0;
    UINT out_off = 0;
    UINT kept = 0;
    auto* base = reinterpret_cast<BYTE*>(pData);

    for (UINT i = 0; i < res && in_off <= cap && cap - in_off >= sizeof(RAWINPUTHEADER); ++i) {
        auto* ri = reinterpret_cast<RAWINPUT*>(base + in_off);
        const UINT sz = ri->header.dwSize;
        if (sz < sizeof(RAWINPUTHEADER) || sz > cap - in_off) break;

        if (input_guard::FilterRaw(ri, sz, blocked)) {
            if (blocked && out_off != in_off) {
                std::memmove(base + out_off, ri, sz);
            }
            out_off = static_cast<UINT>((static_cast<uint64_t>(out_off) + sz + sizeof(void*) - 1) & ~static_cast<uint64_t>(sizeof(void*) - 1));
            ++kept;
        }

        const uint64_t next = (static_cast<uint64_t>(in_off) + sz + sizeof(void*) - 1) & ~static_cast<uint64_t>(sizeof(void*) - 1);
        if (next <= in_off || next > cap) break;
        in_off = static_cast<UINT>(next);
    }

    if (!blocked) return res;
    if (out_off < cap) std::memset(base + out_off, 0, cap - out_off);
    if (pcbSize) *pcbSize = out_off;
    return kept;
}

inline BOOL WINAPI Hook_SetCursorPos(int X, int Y) {
    if (g_ui.open.load(std::memory_order_relaxed)) return TRUE;
    return g_origSetCursorPos(X, Y);
}

inline BOOL WINAPI Hook_ClipCursor(const RECT* lpRect) {
    if (g_ui.open.load(std::memory_order_relaxed)) return g_origClipCursor(nullptr);
    return g_origClipCursor(lpRect);
}

inline BOOL HeldCursorPos(FnGetCursorPos orig, LPPOINT pt) {
    if (!orig) return FALSE;
    if (!pt || !g_ui.open.load(std::memory_order_relaxed)) {
        g_cursor_held.store(false, std::memory_order_relaxed);
        return orig(pt);
    }
    if (!g_cursor_held.load(std::memory_order_relaxed)) {
        POINT now{};
        if (!orig(&now)) return FALSE;
        g_held_cursor_packed.store((static_cast<int64_t>(now.x) << 32) | static_cast<uint32_t>(now.y), std::memory_order_relaxed);
        g_cursor_held.store(true, std::memory_order_relaxed);
    }
    int64_t packed = g_held_cursor_packed.load(std::memory_order_relaxed);
    pt->x = static_cast<LONG>(packed >> 32);
    pt->y = static_cast<LONG>(static_cast<uint32_t>(packed & 0xFFFFFFFFULL));
    return TRUE;
}

inline BOOL WINAPI Hook_GetCursorPos(LPPOINT pt) {
    return HeldCursorPos(g_origGetCursorPos, pt);
}

inline BOOL WINAPI Hook_GetPhysicalCursorPos(LPPOINT pt) {
    return HeldCursorPos(g_origGetPhysicalCursorPos, pt);
}

inline bool IsPostCloseDrainingKey(int vk, SHORT raw_state) noexcept {
    if (vk <= 0 || vk >= 256) return false;
    uint64_t until = input_guard::g_close_drain_until_ms.load(std::memory_order_relaxed);
    if (until == 0) return false;
    if (GetTickCount64() > until) {
        input_guard::g_close_drain_until_ms.store(0, std::memory_order_relaxed);
        input_guard::g_ui_owned_keys.Clear();
        return false;
    }
    if (!input_guard::g_ui_owned_keys.Test(static_cast<unsigned>(vk))) return false;
    if ((raw_state & 0x8000) == 0) {
        input_guard::g_ui_owned_keys.Set(static_cast<unsigned>(vk), false);
        return false;
    }
    return true;
}

inline SHORT WINAPI Hook_GetAsyncKeyState(int vk) {
    const SHORT st = g_origGetAsyncKeyState(vk);
    if (g_ui.open.load(std::memory_order_relaxed)) return 0;
    if (IsPostCloseDrainingKey(vk, st)) return 0;
    return st;
}

inline SHORT WINAPI Hook_GetKeyState(int vk) {
    const SHORT st = g_origGetKeyState(vk);
    if (g_ui.open.load(std::memory_order_relaxed)) return 0;
    if (IsPostCloseDrainingKey(vk, st)) return 0;
    return st;
}

inline BOOL WINAPI Hook_GetKeyboardState(PBYTE keys) {
    const BOOL r = g_origGetKeyboardState(keys);
    if (!r || !keys) return r;
    if (g_ui.open.load(std::memory_order_relaxed)) {
        std::memset(keys, 0, 256);
        return r;
    }
    uint64_t until = input_guard::g_close_drain_until_ms.load(std::memory_order_relaxed);
    if (until != 0) {
        if (GetTickCount64() > until) {
            input_guard::g_close_drain_until_ms.store(0, std::memory_order_relaxed);
            input_guard::g_ui_owned_keys.Clear();
        } else {
            for (int vk = 1; vk < 256; ++vk) {
                if (input_guard::g_ui_owned_keys.Test(static_cast<unsigned>(vk))) {
                    if ((keys[vk] & 0x80) != 0) keys[vk] &= 0x7F;
                    else input_guard::g_ui_owned_keys.Set(static_cast<unsigned>(vk), false);
                }
            }
        }
    }
    return r;
}

inline BOOL WINAPI Hook_TranslateMessage(const MSG* m) {
    if (m && !ime_host::self_translate &&
        (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) &&
        m->hwnd == g_game_hwnd) {
        ime_host::loop_translates.store(true, std::memory_order_relaxed);
    }
    return g_origTranslateMessage(m);
}

inline bool IsDirectInputKeyboardDevice(IDirectInputDevice8W* dev) {
    if (!dev) return false;
    static std::mutex s_mtx;
    static std::unordered_map<void*, uint8_t> s_cache;
    {
        std::lock_guard<std::mutex> lock(s_mtx);
        auto it = s_cache.find(dev);
        if (it != s_cache.end()) return it->second == 1;
    }
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(caps);
    uint8_t is_kbd = (SUCCEEDED(dev->GetCapabilities(&caps)) && ((caps.dwDevType & 0xFF) == DI8DEVTYPE_KEYBOARD)) ? 1 : 2;
    {
        std::lock_guard<std::mutex> lock(s_mtx);
        if (s_cache.size() < 64) s_cache[dev] = is_kbd;
    }
    return is_kbd == 1;
}

inline HRESULT STDMETHODCALLTYPE Hook_DIGetDeviceState(IDirectInputDevice8W* dev, DWORD cb, LPVOID data) {
    if (cb == 256 && data && ime_host::OnDirectInputKeyboardPoll(dev)) {
        std::memset(data, 0, cb);
        return DI_OK;
    }
    HRESULT r = g_origDIGetDeviceState(dev, cb, data);
    if (SUCCEEDED(r) && data && cb == 256 && g_ui.open.load(std::memory_order_relaxed)) {
        std::memset(data, 0, cb);
    }
    return r;
}

inline HRESULT STDMETHODCALLTYPE Hook_DIGetDeviceData(
    IDirectInputDevice8W* dev, DWORD cb, LPDIDEVICEOBJECTDATA data, LPDWORD inout, DWORD flags)
{
    if (IsDirectInputKeyboardDevice(dev) && ime_host::OnDirectInputKeyboardPoll(dev)) {
        if (inout) *inout = 0;
        return DI_OK;
    }
    return g_origDIGetDeviceData(dev, cb, data, inout, flags);
}

inline void EnsureDirectInputHooks() {
    if (g_dinput_hooked.load(std::memory_order_acquire)) return;
    HMODULE hdi = GetModuleHandleW(L"dinput8.dll");
    if (!hdi) return;
    using FnDI8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    auto fnCreate = reinterpret_cast<FnDI8Create>(GetProcAddress(hdi, "DirectInput8Create"));
    if (!fnCreate) return;

    static const GUID kIidDI8W = {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};
    static const GUID kGuidSysKbd = {0x6F1D2B61, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

    IDirectInput8W* di = nullptr;
    if (FAILED(fnCreate(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, kIidDI8W, reinterpret_cast<void**>(&di), nullptr)) || !di) {
        return;
    }
    IDirectInputDevice8W* dev = nullptr;
    if (SUCCEEDED(di->CreateDevice(kGuidSysKbd, &dev, nullptr)) && dev) {
        void** vt = *reinterpret_cast<void***>(dev);
        void* fn_state = vt[9];
        void* fn_data  = vt[10];
        dev->Release();
        di->Release();

        bool ok_s = (MH_CreateHook(fn_state, reinterpret_cast<LPVOID>(&Hook_DIGetDeviceState),
                                   reinterpret_cast<LPVOID*>(&g_origDIGetDeviceState)) == MH_OK &&
                     MH_EnableHook(fn_state) == MH_OK);
        bool ok_d = (MH_CreateHook(fn_data, reinterpret_cast<LPVOID>(&Hook_DIGetDeviceData),
                                   reinterpret_cast<LPVOID*>(&g_origDIGetDeviceData)) == MH_OK &&
                     MH_EnableHook(fn_data) == MH_OK);
        if (ok_s || ok_d) {
            g_dinput_hooked.store(true, std::memory_order_release);
            Log("[Overlay:IME] Hooked DirectInput keyboard (state=%d data=%d).", ok_s ? 1 : 0, ok_d ? 1 : 0);
        }
        return;
    }
    di->Release();
}

inline LRESULT CALLBACK Hook_WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ime_host::wake_msg && msg == ime_host::wake_msg) {
        ime_host::Sync(hwnd);
        return 0;
    }
    if (ime_host::on || ime_host::want.load(std::memory_order_relaxed)) {
        ime_host::Sync(hwnd);
        if (ime_host::on) {
            LRESULT ime_res = 0;
            bool handled = ime_host::HandleMessage(hwnd, msg, wParam, lParam, &ime_res, [](const std::wstring& txt) {
                for (wchar_t ch : txt) {
                    if (ch >= 0x20 && ch != 0x7F) {
                        g_ui.PushEvent({UiEvent::CharInput, 0, 0, 0, static_cast<uint32_t>(ch)});
                    }
                }
            });
            if (handled) return ime_res;
        }
    }

    const bool blocked = g_ui.open.load(std::memory_order_relaxed);
    const bool focus_lost = (msg == WM_KILLFOCUS) || (msg == WM_ACTIVATEAPP && !wParam);
    const bool focus_back = (msg == WM_SETFOCUS)  || (msg == WM_ACTIVATEAPP && wParam);
    const bool edge = (blocked != input_guard::g_was_blocked);

    if (edge && !blocked) {
        // Closing edge: start brief drain for keys pressed inside our UI (e.g. Q / Esc / LMB)
        input_guard::g_close_drain_until_ms.store(GetTickCount64() + 300ULL, std::memory_order_relaxed);
    } else if (edge && blocked) {
        input_guard::g_ui_owned_keys.Clear();
        input_guard::g_close_drain_until_ms.store(0, std::memory_order_relaxed);
    }
    input_guard::g_was_blocked = blocked;

    if (focus_lost || focus_back || edge) {
        SyncMouseToGame(hwnd, focus_lost);
    }

    if (blocked) {
        // Always feed our UI its own events first
        switch (msg) {
            case WM_MOUSEMOVE: {
                float mx = static_cast<float>(static_cast<int16_t>(LOWORD(lParam)));
                float my = static_cast<float>(static_cast<int16_t>(HIWORD(lParam)));
                ScaleClientToBackbuffer(hwnd, mx, my);
                g_ui.PushEvent({UiEvent::MouseMove, mx, my, 0, 0});
                break;
            }
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK: {
                input_guard::g_ui_owned_keys.Set(VK_LBUTTON, true);
                float mx = static_cast<float>(static_cast<int16_t>(LOWORD(lParam)));
                float my = static_cast<float>(static_cast<int16_t>(HIWORD(lParam)));
                ScaleClientToBackbuffer(hwnd, mx, my);
                g_ui.PushEvent({UiEvent::MouseDown, mx, my, 0, 0});
                break;
            }
            case WM_LBUTTONUP: {
                input_guard::g_ui_owned_keys.Set(VK_LBUTTON, false);
                float mx = static_cast<float>(static_cast<int16_t>(LOWORD(lParam)));
                float my = static_cast<float>(static_cast<int16_t>(HIWORD(lParam)));
                ScaleClientToBackbuffer(hwnd, mx, my);
                g_ui.PushEvent({UiEvent::MouseUp, mx, my, 0, 0});
                break;
            }
            case WM_MOUSEWHEEL: {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                g_ui.PushEvent({UiEvent::MouseWheel, 0, 0, delta, 0});
                break;
            }
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN: {
                input_guard::g_ui_owned_keys.Set(static_cast<unsigned>(wParam & 0xFF), true);
                bool ime_owns = (wParam == VK_PROCESSKEY);
                if (!ime_owns && ime_host::on && ime_host::IsComposing()) {
                    switch (wParam) {
                        case VK_RETURN: case VK_ESCAPE: case VK_BACK: case VK_SPACE:
                        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
                        case VK_TAB: case VK_PRIOR: case VK_NEXT:
                            ime_owns = true;
                            break;
                        default: break;
                    }
                }
                if (!ime_owns) {
                    g_ui.PushEvent({UiEvent::KeyDown, 0, 0, 0, static_cast<uint32_t>(wParam)});
                }
                break;
            }
            case WM_KEYUP:
            case WM_SYSKEYUP: {
                input_guard::g_ui_owned_keys.Set(static_cast<unsigned>(wParam & 0xFF), false);
                break;
            }
            case WM_CHAR: {
                g_ui.PushEvent({UiEvent::CharInput, 0, 0, 0, static_cast<uint32_t>(wParam)});
                break;
            }
            default:
                break;
        }

        // Mute game input EXCEPT releases of keys/buttons the game already saw go down
        switch (msg) {
            case WM_SETCURSOR:
                if (LOWORD(lParam) == HTCLIENT) {
                    SetCursor(nullptr);
                    return TRUE;
                }
                break;
            case WM_INPUT:
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
            case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
            case WM_MOUSEWHEEL:  case WM_MOUSEHWHEEL:
            case WM_KEYDOWN:     case WM_KEYUP:
            case WM_SYSKEYDOWN:  case WM_SYSKEYUP:
            case WM_CHAR:        case WM_SYSCHAR:
                if (input_guard::PassWhileBlocked(msg, wParam)) {
                    break; // let tracked release pass through to game WndProc!
                }
                return 0;
            default:
                break;
        }
    }

    input_guard::Delivered(msg, wParam);
    return CallWindowProcW(g_orig_wndproc, hwnd, msg, wParam, lParam);
}

inline void EnsureWndProcHooked(HWND hwnd) {
    if (!hwnd || hwnd == g_game_hwnd) return;
    if (g_game_hwnd && g_orig_wndproc) {
        SetWindowLongPtrW(g_game_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_orig_wndproc));
    }
    g_game_hwnd = hwnd;
    g_orig_wndproc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Hook_WndProc)));
    Log("[Overlay:Input] Hooked WndProc on HWND=%p.", hwnd);
}

// ============================================================
// DX12 / DXGI Present & ExecuteCommandLists Hooks
// ============================================================
using FnPresent        = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using FnPresent1       = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using FnResizeBuffers  = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using FnResizeBuffers1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);

inline FnPresent        g_origPresent        = nullptr;
inline FnPresent1       g_origPresent1       = nullptr;
inline FnResizeBuffers  g_origResizeBuffers  = nullptr;
inline FnResizeBuffers1 g_origResizeBuffers1 = nullptr;

inline std::atomic<bool> g_dx12_hooks_installed{false};

inline void STDMETHODCALLTYPE Hook_ExecuteCommandLists(
    ID3D12CommandQueue* queue,
    UINT num_lists,
    ID3D12CommandList* const* lists)
{
    if (queue) {
        D3D12_COMMAND_QUEUE_DESC qd = queue->GetDesc();
        if (qd.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            ID3D12Device* dev = nullptr;
            if (SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&dev))) && dev) {
                {
                    std::lock_guard<std::mutex> lock(g_queue_map_mtx);
                    g_device_queues[dev] = queue;
                }
                dev->Release();
            }
        }
    }
    g_origExecuteCommandLists(queue, num_lists, lists);
}

inline bool IsRealGameSwapChain(IDXGISwapChain* sc, HWND& out_hwnd) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc))) return false;
    if (!desc.OutputWindow || !IsWindow(desc.OutputWindow)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(desc.OutputWindow, &pid);
    if (pid != GetCurrentProcessId()) return false;
    if (desc.BufferDesc.Width < 320 || desc.BufferDesc.Height < 200) return false;
    if (g_bb_width.load(std::memory_order_relaxed) == 0) {
        g_bb_width.store(desc.BufferDesc.Width, std::memory_order_relaxed);
        g_bb_height.store(desc.BufferDesc.Height, std::memory_order_relaxed);
    }
    out_hwnd = desc.OutputWindow;
    return true;
}

inline void OnBeforePresent(IDXGISwapChain* sc) {
    static thread_local bool s_in_present = false;
    if (s_in_present) return;

    // Hook WndProc early on the first real Present frame so release_guard tracks
    // button/key states from the very first click (100% passthrough while closed).
    if (!g_game_hwnd || g_bb_width.load(std::memory_order_relaxed) == 0) {
        HWND early_hwnd = nullptr;
        if (IsRealGameSwapChain(sc, early_hwnd) && early_hwnd) {
            EnsureWndProcHooked(early_hwnd);
        }
    }

    bool want_open = g_ui.pending_open.load(std::memory_order_acquire);
    bool is_open = g_ui.open.load(std::memory_order_acquire);
    if (!want_open && !is_open) return;

    HWND hwnd = nullptr;
    if (!IsRealGameSwapChain(sc, hwnd)) return;

    IDXGISwapChain3* sc3 = nullptr;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) return;

    ID3D12Device* dev = nullptr;
    ID3D12CommandQueue* q = nullptr;
    if (SUCCEEDED(sc3->GetDevice(IID_PPV_ARGS(&dev))) && dev) {
        {
            std::lock_guard<std::mutex> lock(g_queue_map_mtx);
            auto it = g_device_queues.find(dev);
            if (it != g_device_queues.end()) q = it->second;
        }
        dev->Release();
    }

    if (q) {
        s_in_present = true;
        EnsureWndProcHooked(hwnd);
        EnsureDirectInputHooks();
        if (want_open && g_ui.pending_open.exchange(false, std::memory_order_acq_rel)) {
            g_ui.OpenNow();
        }
        if (g_ui.open.load(std::memory_order_relaxed)) {
            if (!g_origXInput14) {
                if (HMODULE hxi = GetModuleHandleW(L"xinput1_4.dll")) {
                    if (auto fn = GetProcAddress(hxi, "XInputGetState")) {
                        if (MH_CreateHook(reinterpret_cast<LPVOID>(fn), reinterpret_cast<LPVOID>(&Hook_XInput14),
                                          reinterpret_cast<LPVOID*>(&g_origXInput14)) == MH_OK) {
                            MH_EnableHook(reinterpret_cast<LPVOID>(fn));
                        }
                    }
                }
            }
            if (!g_origXInput13) {
                if (HMODULE hxi = GetModuleHandleW(L"xinput1_3.dll")) {
                    if (auto fn = GetProcAddress(hxi, "XInputGetState")) {
                        if (MH_CreateHook(reinterpret_cast<LPVOID>(fn), reinterpret_cast<LPVOID>(&Hook_XInput13),
                                          reinterpret_cast<LPVOID*>(&g_origXInput13)) == MH_OK) {
                            MH_EnableHook(reinterpret_cast<LPVOID>(fn));
                        }
                    }
                }
            }
            FallbackPollGamepadIfNeeded();
            std::lock_guard<std::mutex> lock(g_render_mtx);
            g_renderer.RenderFrame(sc3, q);
        }
        s_in_present = false;
    }

    sc3->Release();
}

inline HRESULT STDMETHODCALLTYPE Hook_Present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    OnBeforePresent(sc);
    return g_origPresent(sc, sync, flags);
}

inline HRESULT STDMETHODCALLTYPE Hook_Present1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    OnBeforePresent(sc);
    return g_origPresent1(sc, sync, flags, params);
}

inline HRESULT STDMETHODCALLTYPE Hook_ResizeBuffers(
    IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags)
{
    {
        std::lock_guard<std::mutex> lock(g_render_mtx);
        if (g_renderer.ready && reinterpret_cast<IDXGISwapChain*>(g_renderer.swapchain) == sc) {
            g_renderer.ReleaseBackbuffers();
        }
    }
    return g_origResizeBuffers(sc, count, w, h, fmt, flags);
}

inline HRESULT STDMETHODCALLTYPE Hook_ResizeBuffers1(
    IDXGISwapChain3* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags,
    const UINT* node_mask, IUnknown* const* present_queues)
{
    {
        std::lock_guard<std::mutex> lock(g_render_mtx);
        if (g_renderer.ready && g_renderer.swapchain == sc) {
            g_renderer.ReleaseBackbuffers();
        }
    }
    return g_origResizeBuffers1(sc, count, w, h, fmt, flags, node_mask, present_queues);
}

inline bool InstallInputHooks() {
    HMODULE huser = GetModuleHandleW(L"user32.dll");
    if (!huser) return false;

    auto hook_api = [](HMODULE mod, const char* name, LPVOID detour, LPVOID* orig) {
        if (auto p = GetProcAddress(mod, name)) {
            if (MH_CreateHook(reinterpret_cast<LPVOID>(p), detour, orig) == MH_OK) {
                MH_EnableHook(reinterpret_cast<LPVOID>(p));
            }
        }
    };

    hook_api(huser, "GetRawInputData",      reinterpret_cast<LPVOID>(&Hook_GetRawInputData),      reinterpret_cast<LPVOID*>(&g_origGetRawInputData));
    hook_api(huser, "GetRawInputBuffer",    reinterpret_cast<LPVOID>(&Hook_GetRawInputBuffer),    reinterpret_cast<LPVOID*>(&g_origGetRawInputBuffer));
    hook_api(huser, "SetCursorPos",         reinterpret_cast<LPVOID>(&Hook_SetCursorPos),         reinterpret_cast<LPVOID*>(&g_origSetCursorPos));
    hook_api(huser, "ClipCursor",           reinterpret_cast<LPVOID>(&Hook_ClipCursor),           reinterpret_cast<LPVOID*>(&g_origClipCursor));
    hook_api(huser, "GetCursorPos",         reinterpret_cast<LPVOID>(&Hook_GetCursorPos),         reinterpret_cast<LPVOID*>(&g_origGetCursorPos));
    hook_api(huser, "GetPhysicalCursorPos", reinterpret_cast<LPVOID>(&Hook_GetPhysicalCursorPos), reinterpret_cast<LPVOID*>(&g_origGetPhysicalCursorPos));
    hook_api(huser, "GetAsyncKeyState",     reinterpret_cast<LPVOID>(&Hook_GetAsyncKeyState),     reinterpret_cast<LPVOID*>(&g_origGetAsyncKeyState));
    hook_api(huser, "GetKeyState",          reinterpret_cast<LPVOID>(&Hook_GetKeyState),          reinterpret_cast<LPVOID*>(&g_origGetKeyState));
    hook_api(huser, "GetKeyboardState",     reinterpret_cast<LPVOID>(&Hook_GetKeyboardState),     reinterpret_cast<LPVOID*>(&g_origGetKeyboardState));
    hook_api(huser, "TranslateMessage",     reinterpret_cast<LPVOID>(&Hook_TranslateMessage),     reinterpret_cast<LPVOID*>(&g_origTranslateMessage));
    EnsureDirectInputHooks();
    return true;
}

inline bool InstallDx12Hooks() {
    if (g_dx12_hooks_installed.load()) return true;

    HMODULE hd3d12 = GetModuleHandleW(L"d3d12.dll");
    HMODULE hdxgi  = GetModuleHandleW(L"dxgi.dll");
    if (!hd3d12 || !hdxgi) return false;

    auto fnCreateDev = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(hd3d12, "D3D12CreateDevice"));
    using FnCreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    auto fnCreateFac = reinterpret_cast<FnCreateFactory>(GetProcAddress(hdxgi, "CreateDXGIFactory1"));
    if (!fnCreateDev || !fnCreateFac) return false;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"NRDO_DummyDX12Wnd";
    RegisterClassExW(&wc);

    HWND dummy_hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                      0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummy_hwnd) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    IDXGIFactory4* fac = nullptr;
    ID3D12Device* dev = nullptr;
    ID3D12CommandQueue* q = nullptr;
    IDXGISwapChain1* sc1 = nullptr;
    IDXGISwapChain3* sc3 = nullptr;
    bool ok = false;

    if (SUCCEEDED(fnCreateFac(IID_PPV_ARGS(&fac))) &&
        SUCCEEDED(fnCreateDev(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (SUCCEEDED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)))) {
            DXGI_SWAP_CHAIN_DESC1 sd{};
            sd.Width = 100;
            sd.Height = 100;
            sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.SampleDesc.Count = 1;
            sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd.BufferCount = 2;
            sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

            if (SUCCEEDED(fac->CreateSwapChainForHwnd(q, dummy_hwnd, &sd, nullptr, nullptr, &sc1)) && sc1) {
                sc1->QueryInterface(IID_PPV_ARGS(&sc3));

                void** q_vt  = *reinterpret_cast<void***>(q);
                void** sc_vt = *reinterpret_cast<void***>(sc3 ? static_cast<IDXGISwapChain*>(sc3) : static_cast<IDXGISwapChain*>(sc1));

                void* fn_ecl     = q_vt[10];
                void* fn_present = sc_vt[8];
                void* fn_resize  = sc_vt[13];
                void* fn_pres1   = sc_vt[22];
                void* fn_res1    = sc3 ? sc_vt[39] : nullptr;

                if (sc3) { sc3->Release(); sc3 = nullptr; }
                sc1->Release(); sc1 = nullptr;
                q->Release(); q = nullptr;
                dev->Release(); dev = nullptr;
                fac->Release(); fac = nullptr;

                auto hook_vt = [](void* target, void* detour, void** orig, const char* name) {
                    if (!target) return false;
                    MH_STATUS st = MH_CreateHook(target, detour, orig);
                    if (st == MH_OK && MH_EnableHook(target) == MH_OK) {
                        Log("[Overlay:DX12] Hooked %s @ %p", name, target);
                        return true;
                    }
                    Log("[Overlay:DX12] Hook %s failed (status=%d)", name, static_cast<int>(st));
                    return false;
                };

                bool h1 = hook_vt(fn_ecl,     reinterpret_cast<void*>(&Hook_ExecuteCommandLists), reinterpret_cast<void**>(&g_origExecuteCommandLists), "ExecuteCommandLists");
                bool h2 = hook_vt(fn_present, reinterpret_cast<void*>(&Hook_Present),             reinterpret_cast<void**>(&g_origPresent),             "Present");
                hook_vt(fn_pres1,   reinterpret_cast<void*>(&Hook_Present1),            reinterpret_cast<void**>(&g_origPresent1),            "Present1");
                hook_vt(fn_resize,  reinterpret_cast<void*>(&Hook_ResizeBuffers),       reinterpret_cast<void**>(&g_origResizeBuffers),       "ResizeBuffers");
                hook_vt(fn_res1,    reinterpret_cast<void*>(&Hook_ResizeBuffers1),      reinterpret_cast<void**>(&g_origResizeBuffers1),      "ResizeBuffers1");

                InstallInputHooks();
                ok = h1 && h2;
                if (ok) g_dx12_hooks_installed.store(true);
            }
        }
    }

    if (sc3) sc3->Release();
    if (sc1) sc1->Release();
    if (q)   q->Release();
    if (dev) dev->Release();
    if (fac) fac->Release();
    DestroyWindow(dummy_hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return ok;
}

inline void ShutdownOverlay() {
    ime_host::SetWant(false);
    if (g_game_hwnd && g_orig_wndproc) {
        SetWindowLongPtrW(g_game_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_orig_wndproc));
        g_orig_wndproc = nullptr;
        g_game_hwnd = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(g_render_mtx);
        g_renderer.Shutdown();
    }
    ReleaseCachedShaders();
}

} // namespace overlay

inline void RequestOpenOverlay() {
    overlay::g_ui.pending_open.store(true, std::memory_order_release);
}

} // namespace mod
