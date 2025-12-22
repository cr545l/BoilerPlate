#include "engine.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>

#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <bx/bx.h>
#include <bx/math.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <imgui.h>

/* ============================================================
 * 임베디드 셰이더 (shaderc로 컴파일된 D3D11 바이트코드)
 * ============================================================ */
#include "shaders/vs_screen.h"
#include "shaders/fs_screen.h"
#include "shaders/vs_3d.h"
#include "shaders/fs_3d.h"

/* ============================================================
 * 풀스크린 쿼드 버텍스 데이터
 * ============================================================ */
struct ScreenVertex {
    float x, y, z;
    float u, v;
};

static ScreenVertex s_screenVertices[] = {
    { -1.0f,  1.0f, 0.0f, 0.0f, 0.0f },
    {  1.0f,  1.0f, 0.0f, 1.0f, 0.0f },
    { -1.0f, -1.0f, 0.0f, 0.0f, 1.0f },
    {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f },
};

static const uint16_t s_screenIndices[] = { 0, 1, 2, 1, 3, 2 };

/* ============================================================
 * EngineContext (bgfx 오프스크린 렌더링용)
 * ============================================================ */
struct EngineContext {
    /* 기본 정보 */
    int width;
    int height;
    uint32_t frame_number;
    uint32_t start_ticks;
    bool initialized;

    /* 입력 상태 */
    int mouse_x;
    int mouse_y;
    bool mouse_buttons[3];

    /* 연결된 윈도우 (화면 표시용) */
    struct EngineWindow* bound_window;

    /* bgfx 오프스크린 렌더링 */
    bgfx::FrameBufferHandle framebuffer;
    bgfx::TextureHandle color_texture;
    bgfx::TextureHandle blit_texture;   /* CPU 읽기용 */
    uint8_t* pixel_buffer;              /* CPU 픽셀 데이터 */
    uint32_t readback_frame;            /* 읽기 요청한 프레임 */
    bool readback_pending;

    /* 2D 렌더링 상태 */
    uint8_t currentR, currentG, currentB, currentA;

    /* 3D 렌더링 상태 */
    float viewMtx[16];
    float projMtx[16];
    float modelMtx[16];

    /* 뷰 ID */
    static const uint8_t VIEW_2D = 0;
    static const uint8_t VIEW_3D = 1;
};

static bool g_sdl_initialized = false;
static bool g_bgfx_initialized = false;
static bool g_bgfx_external = false;  /* 외부에서 초기화됨 (Editor 등) */
static int g_bgfx_ref_count = 0;

/* bgfx 초기화를 위한 공유 리소스 */
static bgfx::ProgramHandle g_program3d = BGFX_INVALID_HANDLE;
static bgfx::UniformHandle g_u_color = BGFX_INVALID_HANDLE;
static bgfx::UniformHandle g_u_params = BGFX_INVALID_HANDLE;
static bgfx::UniformHandle g_s_texColor = BGFX_INVALID_HANDLE;
static bgfx::VertexLayout g_layout3d;
static bool g_shared_resources_created = false;

static void create_shared_resources() {
    if (g_shared_resources_created) return;

    /* 3D 셰이더 프로그램 */
    bgfx::ShaderHandle vsh = bgfx::createShader(
        bgfx::makeRef(vs_3d, sizeof(vs_3d))
    );
    bgfx::ShaderHandle fsh = bgfx::createShader(
        bgfx::makeRef(fs_3d, sizeof(fs_3d))
    );
    g_program3d = bgfx::createProgram(vsh, fsh, true);

    /* 유니폼 */
    g_u_color = bgfx::createUniform("u_color", bgfx::UniformType::Vec4);
    g_u_params = bgfx::createUniform("u_params", bgfx::UniformType::Vec4);
    g_s_texColor = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);

    /* 3D 버텍스 레이아웃 (Position + Normal + TexCoord + Color) */
    g_layout3d.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    g_shared_resources_created = true;
}

static void destroy_shared_resources() {
    if (!g_shared_resources_created) return;

    if (bgfx::isValid(g_program3d)) bgfx::destroy(g_program3d);
    if (bgfx::isValid(g_u_color)) bgfx::destroy(g_u_color);
    if (bgfx::isValid(g_u_params)) bgfx::destroy(g_u_params);
    if (bgfx::isValid(g_s_texColor)) bgfx::destroy(g_s_texColor);

    g_program3d = BGFX_INVALID_HANDLE;
    g_u_color = BGFX_INVALID_HANDLE;
    g_u_params = BGFX_INVALID_HANDLE;
    g_s_texColor = BGFX_INVALID_HANDLE;
    g_shared_resources_created = false;
}

/* ============================================================
 * bgfx 래퍼 API 구현 (Editor에서 사용)
 * ============================================================ */

bool engine_bgfx_init(void* nativeWindowHandle, int width, int height) {
    if (g_bgfx_initialized) return true;

    bgfx::Init init;
    init.type = bgfx::RendererType::Count;
#ifdef _WIN32
    init.platformData.nwh = nativeWindowHandle;
#endif
    init.resolution.width = width;
    init.resolution.height = height;
    init.resolution.reset = BGFX_RESET_VSYNC;

    if (!bgfx::init(init)) {
        return false;
    }

    g_bgfx_initialized = true;
    g_bgfx_external = true;  /* Editor가 초기화함 */
    g_bgfx_ref_count++;

    create_shared_resources();
    return true;
}

void engine_bgfx_shutdown(void) {
    if (!g_bgfx_initialized || !g_bgfx_external) return;

    g_bgfx_ref_count--;
    if (g_bgfx_ref_count <= 0) {
        destroy_shared_resources();
        bgfx::shutdown();
        g_bgfx_initialized = false;
        g_bgfx_external = false;
    }
}

void engine_bgfx_reset(int width, int height) {
    if (!g_bgfx_initialized) return;
    bgfx::reset(width, height, BGFX_RESET_VSYNC);
}

uint32_t engine_bgfx_frame(void) {
    if (!g_bgfx_initialized) return 0;
    return bgfx::frame();
}

const char* engine_bgfx_get_renderer_name(void) {
    if (!g_bgfx_initialized) return "Not initialized";
    return bgfx::getRendererName(bgfx::getRendererType());
}

void engine_bgfx_set_view_clear(uint8_t viewId, uint32_t rgba, float depth) {
    if (!g_bgfx_initialized) return;
    bgfx::setViewClear(viewId, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, depth, 0);
}

void engine_bgfx_set_view_rect(uint8_t viewId, int x, int y, int w, int h) {
    if (!g_bgfx_initialized) return;
    bgfx::setViewRect(viewId, x, y, w, h);
}

void engine_bgfx_touch(uint8_t viewId) {
    if (!g_bgfx_initialized) return;
    bgfx::touch(viewId);
}

uint16_t engine_bgfx_create_texture(int width, int height) {
    if (!g_bgfx_initialized) return UINT16_MAX;
    bgfx::TextureHandle th = bgfx::createTexture2D(
        width, height, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_NONE | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT,
        nullptr
    );
    return th.idx;
}

void engine_bgfx_update_texture(uint16_t handle, int width, int height, const void* data) {
    if (!g_bgfx_initialized) return;
    bgfx::TextureHandle th = { handle };
    if (!bgfx::isValid(th)) return;

    const bgfx::Memory* mem = bgfx::copy(data, width * height * 4);
    bgfx::updateTexture2D(th, 0, 0, 0, 0, width, height, mem);
}

void engine_bgfx_destroy_texture(uint16_t handle) {
    if (!g_bgfx_initialized) return;
    bgfx::TextureHandle th = { handle };
    if (bgfx::isValid(th)) {
        bgfx::destroy(th);
    }
}

void engine_imgui_set_context(void* ctx) {
    ImGui::SetCurrentContext((ImGuiContext*)ctx);
}

EngineContext* engine_create(int width, int height) {
    /* SDL 초기화 (최초 1회) */
    if (!g_sdl_initialized) {
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) < 0) {
            fprintf(stderr, "[Engine] SDL_Init failed: %s\n", SDL_GetError());
            return nullptr;
        }
        g_sdl_initialized = true;
    }

    EngineContext* ctx = (EngineContext*)calloc(1, sizeof(EngineContext));
    if (!ctx) return nullptr;

    ctx->width = width;
    ctx->height = height;
    ctx->frame_number = 0;
    ctx->start_ticks = SDL_GetTicks();
    ctx->framebuffer = BGFX_INVALID_HANDLE;
    ctx->color_texture = BGFX_INVALID_HANDLE;
    ctx->blit_texture = BGFX_INVALID_HANDLE;
    ctx->pixel_buffer = nullptr;
    ctx->readback_pending = false;
    ctx->currentR = ctx->currentG = ctx->currentB = 0;
    ctx->currentA = 255;

    /* 3D 행렬 초기화 */
    bx::mtxIdentity(ctx->viewMtx);
    bx::mtxIdentity(ctx->projMtx);
    bx::mtxIdentity(ctx->modelMtx);

    /* bgfx 초기화 - 외부에서 engine_notify_bgfx_initialized()로 알려줌 */
    if (!g_bgfx_initialized) {
        /* bgfx는 윈도우 핸들이 필요함 - 숨겨진 윈도우 생성 */
        SDL_Window* initWindow = SDL_CreateWindow(
            "bgfx_init",
            SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
            16, 16,
            SDL_WINDOW_HIDDEN
        );
        if (!initWindow) {
            /* 숨겨진 윈도우 실패시 최소화된 윈도우 시도 */
            initWindow = SDL_CreateWindow(
                "bgfx_init",
                SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                16, 16,
                SDL_WINDOW_MINIMIZED
            );
        }
        if (!initWindow) {
            fprintf(stderr, "[Engine] Window creation failed: %s\n", SDL_GetError());
            free(ctx);
            return nullptr;
        }

        SDL_SysWMinfo wmi;
        SDL_VERSION(&wmi.version);
        if (!SDL_GetWindowWMInfo(initWindow, &wmi)) {
            fprintf(stderr, "[Engine] SDL_GetWindowWMInfo failed\n");
            SDL_DestroyWindow(initWindow);
            free(ctx);
            return nullptr;
        }

        bgfx::Init init;
        init.type = bgfx::RendererType::Count;
#ifdef _WIN32
        init.platformData.nwh = wmi.info.win.window;
#endif
        init.resolution.width = 16;
        init.resolution.height = 16;
        init.resolution.reset = BGFX_RESET_NONE;

        if (!bgfx::init(init)) {
            fprintf(stderr, "[Engine] bgfx init failed\n");
            SDL_DestroyWindow(initWindow);
            free(ctx);
            return nullptr;
        }

        g_bgfx_initialized = true;
    }
    g_bgfx_ref_count++;

    /* 공유 리소스 생성 */
    create_shared_resources();

    /* 오프스크린 프레임버퍼 생성 */
    ctx->color_texture = bgfx::createTexture2D(
        width, height, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT
    );

    bgfx::TextureHandle attachments[] = { ctx->color_texture };
    ctx->framebuffer = bgfx::createFrameBuffer(1, attachments, true);

    /* CPU 읽기용 텍스처 (BLIT_DST 플래그) */
    ctx->blit_texture = bgfx::createTexture2D(
        width, height, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK
    );

    /* 픽셀 버퍼 할당 */
    ctx->pixel_buffer = (uint8_t*)calloc(width * height * 4, 1);
    if (!ctx->pixel_buffer) {
        bgfx::destroy(ctx->framebuffer);
        bgfx::destroy(ctx->blit_texture);
        g_bgfx_ref_count--;
        if (g_bgfx_ref_count <= 0 && g_bgfx_initialized) {
            destroy_shared_resources();
            bgfx::shutdown();
            g_bgfx_initialized = false;
        }
        free(ctx);
        return nullptr;
    }

    ctx->initialized = true;
    return ctx;
}

void engine_destroy(EngineContext* ctx) {
    if (!ctx) return;

    /* 픽셀 버퍼 해제 */
    if (ctx->pixel_buffer) {
        free(ctx->pixel_buffer);
        ctx->pixel_buffer = nullptr;
    }

    /* bgfx 리소스 해제 */
    if (bgfx::isValid(ctx->framebuffer)) {
        bgfx::destroy(ctx->framebuffer);
    }
    if (bgfx::isValid(ctx->blit_texture)) {
        bgfx::destroy(ctx->blit_texture);
    }

    g_bgfx_ref_count--;

    /* 마지막 참조일 때 bgfx 종료 (외부 초기화된 경우 제외) */
    if (g_bgfx_ref_count <= 0 && g_bgfx_initialized && !g_bgfx_external) {
        destroy_shared_resources();
        bgfx::shutdown();
        g_bgfx_initialized = false;
    }

    free(ctx);
}

bool engine_resize(EngineContext* ctx, int width, int height) {
    if (!ctx || width <= 0 || height <= 0) return false;
    if (ctx->width == width && ctx->height == height) return true;

    /* 기존 리소스 해제 */
    if (bgfx::isValid(ctx->framebuffer)) {
        bgfx::destroy(ctx->framebuffer);
    }
    if (bgfx::isValid(ctx->blit_texture)) {
        bgfx::destroy(ctx->blit_texture);
    }
    if (ctx->pixel_buffer) {
        free(ctx->pixel_buffer);
        ctx->pixel_buffer = nullptr;
    }

    /* 새 크기로 프레임버퍼 재생성 */
    ctx->color_texture = bgfx::createTexture2D(
        width, height, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT
    );

    bgfx::TextureHandle attachments[] = { ctx->color_texture };
    ctx->framebuffer = bgfx::createFrameBuffer(1, attachments, true);

    /* CPU 읽기용 텍스처 재생성 */
    ctx->blit_texture = bgfx::createTexture2D(
        width, height, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK
    );

    /* 픽셀 버퍼 재할당 */
    ctx->pixel_buffer = (uint8_t*)calloc(width * height * 4, 1);
    if (!ctx->pixel_buffer) {
        return false;
    }

    ctx->width = width;
    ctx->height = height;
    ctx->readback_pending = false;
    return true;
}

void engine_begin_frame(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;
    ctx->frame_number++;

    /* 프레임버퍼에 렌더링 시작 */
    bgfx::setViewFrameBuffer(EngineContext::VIEW_2D, ctx->framebuffer);
    bgfx::setViewRect(EngineContext::VIEW_2D, 0, 0, ctx->width, ctx->height);
    bgfx::setViewClear(EngineContext::VIEW_2D,
        BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
        0x000000ff, 1.0f, 0);

    /* 2D 직교 투영 설정 */
    float ortho[16];
    bx::mtxOrtho(ortho, 0.0f, (float)ctx->width, (float)ctx->height, 0.0f,
                 0.0f, 100.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);
    float identity[16];
    bx::mtxIdentity(identity);
    bgfx::setViewTransform(EngineContext::VIEW_2D, identity, ortho);

    bgfx::touch(EngineContext::VIEW_2D);
}

void engine_end_frame(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;

    /* 프레임버퍼 내용을 읽기용 텍스처로 복사 */
    bgfx::blit(EngineContext::VIEW_2D + 100, ctx->blit_texture, 0, 0,
               ctx->color_texture, 0, 0, ctx->width, ctx->height);

    /* 비동기 읽기 요청 */
    ctx->readback_frame = bgfx::readTexture(ctx->blit_texture, ctx->pixel_buffer);
    ctx->readback_pending = true;

    /* EngineWindow가 없는 경우: 프레임 제출 및 읽기 완료 대기 */
    if (!ctx->bound_window) {
        bgfx::frame();
        while (bgfx::frame() < ctx->readback_frame) {
            /* 대기 */
        }
        ctx->readback_pending = false;
    }
    /* EngineWindow가 있는 경우: engine_window_present()에서 처리 */
}

uint8_t* engine_get_pixels(EngineContext* ctx) {
    if (!ctx || !ctx->pixel_buffer) return nullptr;

    /* 읽기가 아직 완료되지 않았으면 완료까지 대기 */
    if (ctx->readback_pending && ctx->bound_window) {
        while (bgfx::frame() < ctx->readback_frame) {
            /* 대기 */
        }
        ctx->readback_pending = false;
    }

    return ctx->pixel_buffer;
}

int engine_get_width(EngineContext* ctx) {
    return ctx ? ctx->width : 0;
}

int engine_get_height(EngineContext* ctx) {
    return ctx ? ctx->height : 0;
}

uint32_t engine_get_frame_number(EngineContext* ctx) {
    return ctx ? ctx->frame_number : 0;
}

void engine_set_color(EngineContext* ctx, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!ctx) return;
    ctx->currentR = r;
    ctx->currentG = g;
    ctx->currentB = b;
    ctx->currentA = a;
}

void engine_clear(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;

    /* 현재 색상으로 화면 클리어 */
    uint32_t clearColor =
        ((uint32_t)ctx->currentR << 24) |
        ((uint32_t)ctx->currentG << 16) |
        ((uint32_t)ctx->currentB << 8) |
        ((uint32_t)ctx->currentA);

    bgfx::setViewClear(EngineContext::VIEW_2D,
        BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
        clearColor, 1.0f, 0);
    bgfx::touch(EngineContext::VIEW_2D);
}

/* 2D 버텍스 구조체 */
struct Vertex2D {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    uint32_t color;
};

static void submit_2d_triangles(EngineContext* ctx, const Vertex2D* vertices, int numVerts,
                                 const uint16_t* indices, int numIndices) {
    if (!bgfx::isValid(g_program3d)) return;

    bgfx::TransientVertexBuffer tvb;
    bgfx::TransientIndexBuffer tib;

    if (bgfx::getAvailTransientVertexBuffer(numVerts, g_layout3d) < (uint32_t)numVerts ||
        bgfx::getAvailTransientIndexBuffer(numIndices) < (uint32_t)numIndices) {
        return;
    }

    bgfx::allocTransientVertexBuffer(&tvb, numVerts, g_layout3d);
    bgfx::allocTransientIndexBuffer(&tib, numIndices);

    bx::memCopy(tvb.data, vertices, numVerts * sizeof(Vertex2D));
    bx::memCopy(tib.data, indices, numIndices * sizeof(uint16_t));

    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setIndexBuffer(&tib);

    /* 색상 유니폼 (흰색 - 버텍스 컬러 사용) */
    float colorF[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    bgfx::setUniform(g_u_color, colorF);

    /* params: x=useTexture(0), y=useLighting(0) */
    float params[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    bgfx::setUniform(g_u_params, params);

    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                   BGFX_STATE_BLEND_ALPHA);
    bgfx::submit(EngineContext::VIEW_2D, g_program3d);
}

void engine_draw_point(EngineContext* ctx, int x, int y) {
    if (!ctx || !ctx->initialized) return;

    /* 점을 작은 사각형으로 그리기 */
    uint32_t color = ((uint32_t)ctx->currentA << 24) |
                     ((uint32_t)ctx->currentB << 16) |
                     ((uint32_t)ctx->currentG << 8) |
                     ((uint32_t)ctx->currentR);

    float fx = (float)x;
    float fy = (float)y;

    Vertex2D vertices[] = {
        { fx,     fy,     0, 0, 0, 1, 0, 0, color },
        { fx + 1, fy,     0, 0, 0, 1, 0, 0, color },
        { fx + 1, fy + 1, 0, 0, 0, 1, 0, 0, color },
        { fx,     fy + 1, 0, 0, 0, 1, 0, 0, color },
    };
    uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };

    submit_2d_triangles(ctx, vertices, 4, indices, 6);
}

void engine_draw_line(EngineContext* ctx, int x1, int y1, int x2, int y2) {
    if (!ctx || !ctx->initialized) return;

    uint32_t color = ((uint32_t)ctx->currentA << 24) |
                     ((uint32_t)ctx->currentB << 16) |
                     ((uint32_t)ctx->currentG << 8) |
                     ((uint32_t)ctx->currentR);

    float fx1 = (float)x1, fy1 = (float)y1;
    float fx2 = (float)x2, fy2 = (float)y2;

    /* 선을 두꺼운 쿼드로 그리기 */
    float dx = fx2 - fx1;
    float dy = fy2 - fy1;
    float len = bx::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) len = 0.001f;

    /* 수직 방향 (두께 0.5) */
    float nx = -dy / len * 0.5f;
    float ny = dx / len * 0.5f;

    Vertex2D vertices[] = {
        { fx1 + nx, fy1 + ny, 0, 0, 0, 1, 0, 0, color },
        { fx1 - nx, fy1 - ny, 0, 0, 0, 1, 0, 0, color },
        { fx2 - nx, fy2 - ny, 0, 0, 0, 1, 0, 0, color },
        { fx2 + nx, fy2 + ny, 0, 0, 0, 1, 0, 0, color },
    };
    uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };

    submit_2d_triangles(ctx, vertices, 4, indices, 6);
}

void engine_draw_rect(EngineContext* ctx, int x, int y, int w, int h) {
    if (!ctx || !ctx->initialized) return;

    /* 테두리 사각형: 4개의 선 */
    engine_draw_line(ctx, x, y, x + w, y);           /* 상단 */
    engine_draw_line(ctx, x + w, y, x + w, y + h);   /* 우측 */
    engine_draw_line(ctx, x + w, y + h, x, y + h);   /* 하단 */
    engine_draw_line(ctx, x, y + h, x, y);           /* 좌측 */
}

void engine_fill_rect(EngineContext* ctx, int x, int y, int w, int h) {
    if (!ctx || !ctx->initialized) return;

    uint32_t color = ((uint32_t)ctx->currentA << 24) |
                     ((uint32_t)ctx->currentB << 16) |
                     ((uint32_t)ctx->currentG << 8) |
                     ((uint32_t)ctx->currentR);

    float fx = (float)x;
    float fy = (float)y;
    float fw = (float)w;
    float fh = (float)h;

    Vertex2D vertices[] = {
        { fx,      fy,      0, 0, 0, 1, 0, 0, color },
        { fx + fw, fy,      0, 0, 0, 1, 0, 0, color },
        { fx + fw, fy + fh, 0, 0, 0, 1, 0, 0, color },
        { fx,      fy + fh, 0, 0, 0, 1, 0, 0, color },
    };
    uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };

    submit_2d_triangles(ctx, vertices, 4, indices, 6);
}

float engine_get_time(EngineContext* ctx) {
    if (!ctx) return 0.0f;
    return (SDL_GetTicks() - ctx->start_ticks) / 1000.0f;
}

/* ============================================================
 * 입력 API
 * ============================================================ */
void engine_set_mouse_position(EngineContext* ctx, int x, int y) {
    if (!ctx) return;
    ctx->mouse_x = x;
    ctx->mouse_y = y;
}

void engine_set_mouse_button(EngineContext* ctx, int button, bool pressed) {
    if (!ctx || button < 0 || button > 2) return;
    ctx->mouse_buttons[button] = pressed;
}

int engine_get_mouse_x(EngineContext* ctx) {
    return ctx ? ctx->mouse_x : 0;
}

int engine_get_mouse_y(EngineContext* ctx) {
    return ctx ? ctx->mouse_y : 0;
}

bool engine_get_mouse_button(EngineContext* ctx, int button) {
    if (!ctx || button < 0 || button > 2) return false;
    return ctx->mouse_buttons[button];
}

/* ============================================================
 * Window API (bgfx 렌더링)
 * ============================================================ */
struct EngineWindow {
    SDL_Window* window;
    int width;
    int height;
    bool should_close;
    bool bgfx_initialized;

    /* 2D 스크린 렌더링용 bgfx 리소스 */
    bgfx::TextureHandle texture;
    bgfx::VertexBufferHandle vbh;
    bgfx::IndexBufferHandle ibh;
    bgfx::ProgramHandle program;
    bgfx::UniformHandle s_texColor;
    bgfx::VertexLayout layout;
    int texture_width;
    int texture_height;

    /* 3D 렌더링용 bgfx 리소스 */
    bgfx::ProgramHandle program3d;
    bgfx::UniformHandle u_color;
    bgfx::UniformHandle u_params;
    bgfx::UniformHandle s_texColor3d;
    bgfx::VertexLayout layout3d;
    float viewMtx[16];
    float projMtx[16];
    float modelMtx[16];
    bool in3dMode;
};

EngineWindow* engine_window_create(int width, int height, const char* title) {
    if (!g_sdl_initialized) {
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) < 0) {
            return nullptr;
        }
        g_sdl_initialized = true;
    }

    EngineWindow* win = (EngineWindow*)calloc(1, sizeof(EngineWindow));
    if (!win) return nullptr;

    win->width = width;
    win->height = height;
    win->should_close = false;
    win->bgfx_initialized = false;
    win->texture_width = 0;
    win->texture_height = 0;

    win->window = SDL_CreateWindow(
        title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        width, height,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!win->window) {
        free(win);
        return nullptr;
    }

    /* bgfx 초기화 */
    if (!g_bgfx_initialized) {
        SDL_SysWMinfo wmi;
        SDL_VERSION(&wmi.version);
        if (SDL_GetWindowWMInfo(win->window, &wmi)) {
            bgfx::Init init;
            init.type = bgfx::RendererType::Count;  /* 자동 선택 */
#ifdef _WIN32
            init.platformData.nwh = wmi.info.win.window;
#endif
            init.resolution.width = width;
            init.resolution.height = height;
            init.resolution.reset = BGFX_RESET_VSYNC;

            if (bgfx::init(init)) {
                bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x303030ff, 1.0f, 0);
                bgfx::setViewRect(0, 0, 0, width, height);
                g_bgfx_initialized = true;
                win->bgfx_initialized = true;
                g_bgfx_ref_count++;

                /* 공유 리소스 생성 */
                create_shared_resources();
            }
        }
    } else {
        win->bgfx_initialized = true;
        g_bgfx_ref_count++;
    }

    if (win->bgfx_initialized) {
        /* 버텍스 레이아웃 */
        win->layout.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();

        /* 버텍스/인덱스 버퍼 */
        win->vbh = bgfx::createVertexBuffer(
            bgfx::makeRef(s_screenVertices, sizeof(s_screenVertices)),
            win->layout
        );
        win->ibh = bgfx::createIndexBuffer(
            bgfx::makeRef(s_screenIndices, sizeof(s_screenIndices))
        );

        /* 셰이더 프로그램 */
        bgfx::ShaderHandle vsh = bgfx::createShader(
            bgfx::makeRef(vs_screen, sizeof(vs_screen))
        );
        bgfx::ShaderHandle fsh = bgfx::createShader(
            bgfx::makeRef(fs_screen, sizeof(fs_screen))
        );
        win->program = bgfx::createProgram(vsh, fsh, true);

        /* 텍스처 유니폼 */
        win->s_texColor = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);

        /* 텍스처는 나중에 생성 */
        win->texture = BGFX_INVALID_HANDLE;

        /* ============================================================
         * 3D 렌더링 리소스 초기화
         * ============================================================ */
        /* 3D 버텍스 레이아웃 */
        win->layout3d.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .end();

        /* 3D 셰이더 프로그램 */
        bgfx::ShaderHandle vsh3d = bgfx::createShader(
            bgfx::makeRef(vs_3d, sizeof(vs_3d))
        );
        bgfx::ShaderHandle fsh3d = bgfx::createShader(
            bgfx::makeRef(fs_3d, sizeof(fs_3d))
        );
        win->program3d = bgfx::createProgram(vsh3d, fsh3d, true);

        /* 3D 유니폼 */
        win->u_color = bgfx::createUniform("u_color", bgfx::UniformType::Vec4);
        win->u_params = bgfx::createUniform("u_params", bgfx::UniformType::Vec4);
        win->s_texColor3d = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);

        /* 행렬 초기화 */
        bx::mtxIdentity(win->viewMtx);
        bx::mtxIdentity(win->projMtx);
        bx::mtxIdentity(win->modelMtx);
        win->in3dMode = false;
    }

    return win;
}

bool engine_window_resize(EngineWindow* win, int width, int height) {
    if (!win || width <= 0 || height <= 0) return false;

    win->width = width;
    win->height = height;

    if (win->bgfx_initialized) {
        bgfx::reset(width, height, BGFX_RESET_VSYNC);
        bgfx::setViewRect(0, 0, 0, width, height);
    }

    return true;
}

void engine_window_destroy(EngineWindow* win) {
    if (!win) return;

    if (win->bgfx_initialized && g_bgfx_initialized) {
        /* 2D 리소스 정리 */
        if (bgfx::isValid(win->texture)) bgfx::destroy(win->texture);
        if (bgfx::isValid(win->vbh)) bgfx::destroy(win->vbh);
        if (bgfx::isValid(win->ibh)) bgfx::destroy(win->ibh);
        if (bgfx::isValid(win->program)) bgfx::destroy(win->program);
        if (bgfx::isValid(win->s_texColor)) bgfx::destroy(win->s_texColor);

        /* 3D 리소스 정리 */
        if (bgfx::isValid(win->program3d)) bgfx::destroy(win->program3d);
        if (bgfx::isValid(win->u_color)) bgfx::destroy(win->u_color);
        if (bgfx::isValid(win->u_params)) bgfx::destroy(win->u_params);
        if (bgfx::isValid(win->s_texColor3d)) bgfx::destroy(win->s_texColor3d);

        g_bgfx_ref_count--;

        /* 마지막 참조일 때 bgfx 종료 (외부 초기화된 경우 제외) */
        if (g_bgfx_ref_count <= 0 && g_bgfx_initialized && !g_bgfx_external) {
            destroy_shared_resources();
            bgfx::shutdown();
            g_bgfx_initialized = false;
        }
    }

    if (win->window) SDL_DestroyWindow(win->window);
    free(win);
}

void engine_window_present(EngineWindow* win, EngineContext* ctx) {
    if (!win || !ctx) return;
    if (!win->bgfx_initialized) return;

    int ctxWidth = engine_get_width(ctx);
    int ctxHeight = engine_get_height(ctx);
    uint8_t* pixels = engine_get_pixels(ctx);

    if (!pixels || ctxWidth <= 0 || ctxHeight <= 0) return;

    /* 텍스처 크기가 다르면 재생성 */
    if (win->texture_width != ctxWidth || win->texture_height != ctxHeight) {
        if (bgfx::isValid(win->texture)) {
            bgfx::destroy(win->texture);
        }
        win->texture = bgfx::createTexture2D(
            ctxWidth, ctxHeight,
            false, 1,
            bgfx::TextureFormat::RGBA8,
            BGFX_TEXTURE_NONE | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT,
            nullptr
        );
        win->texture_width = ctxWidth;
        win->texture_height = ctxHeight;
    }

    /* 텍스처 업데이트 */
    const bgfx::Memory* mem = bgfx::alloc(ctxWidth * ctxHeight * 4);
    bx::memCopy(mem->data, pixels, ctxWidth * ctxHeight * 4);
    bgfx::updateTexture2D(win->texture, 0, 0, 0, 0, ctxWidth, ctxHeight, mem);

    /* 렌더링 - 기본 프레임버퍼(화면)로 리셋 */
    bgfx::setViewFrameBuffer(0, BGFX_INVALID_HANDLE);
    bgfx::setViewRect(0, 0, 0, win->width, win->height);
    bgfx::setViewClear(0, BGFX_CLEAR_COLOR, 0x000000ff, 1.0f, 0);
    bgfx::touch(0);

    bgfx::setVertexBuffer(0, win->vbh);
    bgfx::setIndexBuffer(win->ibh);
    bgfx::setTexture(0, win->s_texColor, win->texture);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(0, win->program);

    bgfx::frame();
}

bool engine_window_poll_events(EngineWindow* win, EngineContext* ctx) {
    if (!win) return false;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            win->should_close = true;
        }
        if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) {
            win->should_close = true;
        }
        /* 창 크기 변경 이벤트 처리 */
        if (event.type == SDL_WINDOWEVENT) {
            if (event.window.event == SDL_WINDOWEVENT_RESIZED ||
                event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                int new_width = event.window.data1;
                int new_height = event.window.data2;

                engine_window_resize(win, new_width, new_height);
                if (ctx) {
                    engine_resize(ctx, new_width, new_height);
                }
            }
        }
        if (ctx) {
            if (event.type == SDL_MOUSEMOTION) {
                engine_set_mouse_position(ctx, event.motion.x, event.motion.y);
            }
            if (event.type == SDL_MOUSEBUTTONDOWN) {
                int btn = -1;
                if (event.button.button == SDL_BUTTON_LEFT) btn = ENGINE_MOUSE_LEFT;
                else if (event.button.button == SDL_BUTTON_RIGHT) btn = ENGINE_MOUSE_RIGHT;
                else if (event.button.button == SDL_BUTTON_MIDDLE) btn = ENGINE_MOUSE_MIDDLE;
                if (btn >= 0) engine_set_mouse_button(ctx, btn, true);
            }
            if (event.type == SDL_MOUSEBUTTONUP) {
                int btn = -1;
                if (event.button.button == SDL_BUTTON_LEFT) btn = ENGINE_MOUSE_LEFT;
                else if (event.button.button == SDL_BUTTON_RIGHT) btn = ENGINE_MOUSE_RIGHT;
                else if (event.button.button == SDL_BUTTON_MIDDLE) btn = ENGINE_MOUSE_MIDDLE;
                if (btn >= 0) engine_set_mouse_button(ctx, btn, false);
            }
        }
    }
    return !win->should_close;
}

bool engine_window_should_close(EngineWindow* win) {
    return win ? win->should_close : true;
}

void engine_bind_window(EngineContext* ctx, EngineWindow* win) {
    if (ctx) ctx->bound_window = win;
}

EngineWindow* engine_get_window(EngineContext* ctx) {
    return ctx ? ctx->bound_window : nullptr;
}

/* ============================================================
 * 3D 렌더링 API 구현
 * ============================================================ */

/* 3D 버텍스 구조체 */
struct Vertex3D {
    float x, y, z;       /* Position */
    float nx, ny, nz;    /* Normal */
    float u, v;          /* TexCoord */
    uint32_t color;      /* Color (ABGR) */
};

/* 메시 저장소 */
struct MeshData {
    bgfx::VertexBufferHandle vbh;
    bgfx::IndexBufferHandle ibh;
    bool valid;
};
static MeshData g_meshes[256];
static int g_meshCount = 0;

void engine3d_set_view(EngineContext* ctx,
    float eyeX, float eyeY, float eyeZ,
    float atX, float atY, float atZ,
    float upX, float upY, float upZ)
{
    if (!ctx || !ctx->initialized) return;
    bx::Vec3 eye = { eyeX, eyeY, eyeZ };
    bx::Vec3 at = { atX, atY, atZ };
    bx::Vec3 up = { upX, upY, upZ };
    bx::mtxLookAt(ctx->viewMtx, eye, at, up);
}

void engine3d_set_projection(EngineContext* ctx,
    float fovY, float aspect, float nearZ, float farZ)
{
    if (!ctx || !ctx->initialized) return;
    bx::mtxProj(ctx->projMtx, fovY, aspect, nearZ, farZ, bgfx::getCaps()->homogeneousDepth);
}

void engine3d_set_ortho(EngineContext* ctx,
    float left, float right, float bottom, float top, float nearZ, float farZ)
{
    if (!ctx || !ctx->initialized) return;
    bx::mtxOrtho(ctx->projMtx, left, right, bottom, top, nearZ, farZ, 0.0f, bgfx::getCaps()->homogeneousDepth);
}

void engine3d_set_transform(EngineContext* ctx,
    float posX, float posY, float posZ,
    float rotX, float rotY, float rotZ,
    float scaleX, float scaleY, float scaleZ)
{
    if (!ctx || !ctx->initialized) return;

    float mtxS[16], mtxR[16], mtxT[16], mtxTmp[16];
    bx::mtxScale(mtxS, scaleX, scaleY, scaleZ);
    bx::mtxRotateXYZ(mtxR, rotX, rotY, rotZ);
    bx::mtxTranslate(mtxT, posX, posY, posZ);

    bx::mtxMul(mtxTmp, mtxS, mtxR);
    bx::mtxMul(ctx->modelMtx, mtxTmp, mtxT);
}

void engine3d_set_transform_matrix(EngineContext* ctx, const float* mtx) {
    if (!ctx || !ctx->initialized || !mtx) return;
    bx::memCopy(ctx->modelMtx, mtx, sizeof(float) * 16);
}

EngineMesh engine3d_create_mesh(
    const float* vertices, uint32_t vertexCount, uint32_t vertexStride,
    const uint16_t* indices, uint32_t indexCount)
{
    EngineMesh result = ENGINE_INVALID_HANDLE;
    if (!vertices || !indices || g_meshCount >= 256) return result;

    /* 버텍스 레이아웃이 초기화된 윈도우 필요 */
    if (!g_bgfx_initialized) return result;

    /* 메모리 복사 */
    const bgfx::Memory* vbMem = bgfx::alloc(vertexCount * vertexStride);
    bx::memCopy(vbMem->data, vertices, vertexCount * vertexStride);

    const bgfx::Memory* ibMem = bgfx::alloc(indexCount * sizeof(uint16_t));
    bx::memCopy(ibMem->data, indices, indexCount * sizeof(uint16_t));

    /* 버텍스 레이아웃 (Position + Normal + TexCoord + Color) */
    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    bgfx::VertexBufferHandle vbh = bgfx::createVertexBuffer(vbMem, layout);
    bgfx::IndexBufferHandle ibh = bgfx::createIndexBuffer(ibMem);

    if (bgfx::isValid(vbh) && bgfx::isValid(ibh)) {
        int idx = g_meshCount++;
        g_meshes[idx].vbh = vbh;
        g_meshes[idx].ibh = ibh;
        g_meshes[idx].valid = true;
        result.idx = (uint16_t)idx;
    }

    return result;
}

void engine3d_destroy_mesh(EngineMesh mesh) {
    if (mesh.idx >= 256 || !g_meshes[mesh.idx].valid) return;

    bgfx::destroy(g_meshes[mesh.idx].vbh);
    bgfx::destroy(g_meshes[mesh.idx].ibh);
    g_meshes[mesh.idx].valid = false;
}

EngineMesh engine3d_create_cube(float size) {
    float s = size * 0.5f;
    uint32_t white = 0xFFFFFFFF;

    Vertex3D vertices[] = {
        /* Front face */
        { -s, -s,  s,  0,  0,  1,  0, 1, white },
        {  s, -s,  s,  0,  0,  1,  1, 1, white },
        {  s,  s,  s,  0,  0,  1,  1, 0, white },
        { -s,  s,  s,  0,  0,  1,  0, 0, white },
        /* Back face */
        {  s, -s, -s,  0,  0, -1,  0, 1, white },
        { -s, -s, -s,  0,  0, -1,  1, 1, white },
        { -s,  s, -s,  0,  0, -1,  1, 0, white },
        {  s,  s, -s,  0,  0, -1,  0, 0, white },
        /* Top face */
        { -s,  s,  s,  0,  1,  0,  0, 1, white },
        {  s,  s,  s,  0,  1,  0,  1, 1, white },
        {  s,  s, -s,  0,  1,  0,  1, 0, white },
        { -s,  s, -s,  0,  1,  0,  0, 0, white },
        /* Bottom face */
        { -s, -s, -s,  0, -1,  0,  0, 1, white },
        {  s, -s, -s,  0, -1,  0,  1, 1, white },
        {  s, -s,  s,  0, -1,  0,  1, 0, white },
        { -s, -s,  s,  0, -1,  0,  0, 0, white },
        /* Right face */
        {  s, -s,  s,  1,  0,  0,  0, 1, white },
        {  s, -s, -s,  1,  0,  0,  1, 1, white },
        {  s,  s, -s,  1,  0,  0,  1, 0, white },
        {  s,  s,  s,  1,  0,  0,  0, 0, white },
        /* Left face */
        { -s, -s, -s, -1,  0,  0,  0, 1, white },
        { -s, -s,  s, -1,  0,  0,  1, 1, white },
        { -s,  s,  s, -1,  0,  0,  1, 0, white },
        { -s,  s, -s, -1,  0,  0,  0, 0, white },
    };

    uint16_t indices[] = {
        0,  1,  2,  0,  2,  3,   /* Front */
        4,  5,  6,  4,  6,  7,   /* Back */
        8,  9, 10,  8, 10, 11,   /* Top */
       12, 13, 14, 12, 14, 15,   /* Bottom */
       16, 17, 18, 16, 18, 19,   /* Right */
       20, 21, 22, 20, 22, 23,   /* Left */
    };

    return engine3d_create_mesh((float*)vertices, 24, sizeof(Vertex3D), indices, 36);
}

EngineMesh engine3d_create_plane(float width, float height) {
    float w = width * 0.5f;
    float h = height * 0.5f;
    uint32_t white = 0xFFFFFFFF;

    Vertex3D vertices[] = {
        { -w, 0, -h,  0, 1, 0,  0, 0, white },
        {  w, 0, -h,  0, 1, 0,  1, 0, white },
        {  w, 0,  h,  0, 1, 0,  1, 1, white },
        { -w, 0,  h,  0, 1, 0,  0, 1, white },
    };

    uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };

    return engine3d_create_mesh((float*)vertices, 4, sizeof(Vertex3D), indices, 6);
}

EngineTexture engine3d_create_texture(int width, int height, const void* data) {
    EngineTexture result = ENGINE_INVALID_HANDLE;
    if (!data || width <= 0 || height <= 0) return result;

    const bgfx::Memory* mem = bgfx::alloc(width * height * 4);
    bx::memCopy(mem->data, data, width * height * 4);

    bgfx::TextureHandle th = bgfx::createTexture2D(
        width, height, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_NONE | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT,
        mem
    );

    if (bgfx::isValid(th)) {
        result.idx = th.idx;
    }
    return result;
}

void engine3d_destroy_texture(EngineTexture tex) {
    bgfx::TextureHandle th = { tex.idx };
    if (bgfx::isValid(th)) {
        bgfx::destroy(th);
    }
}

void engine3d_begin(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;

    /* 프레임버퍼에 3D 렌더링 */
    bgfx::setViewFrameBuffer(EngineContext::VIEW_3D, ctx->framebuffer);
    bgfx::setViewRect(EngineContext::VIEW_3D, 0, 0, ctx->width, ctx->height);
    bgfx::setViewTransform(EngineContext::VIEW_3D, ctx->viewMtx, ctx->projMtx);
}

void engine3d_clear(EngineContext* ctx, uint32_t rgba, float depth) {
    if (!ctx || !ctx->initialized) return;
    bgfx::setViewClear(EngineContext::VIEW_3D, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, depth, 0);
    bgfx::touch(EngineContext::VIEW_3D);
}

void engine3d_draw_mesh(EngineContext* ctx, EngineMesh mesh, uint32_t color) {
    if (!ctx || !ctx->initialized) return;
    if (mesh.idx >= 256 || !g_meshes[mesh.idx].valid) return;

    bgfx::setTransform(ctx->modelMtx);
    bgfx::setVertexBuffer(0, g_meshes[mesh.idx].vbh);
    bgfx::setIndexBuffer(g_meshes[mesh.idx].ibh);

    /* 색상 유니폼 설정 (RGBA -> float4) */
    float colorF[4] = {
        ((color >> 24) & 0xFF) / 255.0f,
        ((color >> 16) & 0xFF) / 255.0f,
        ((color >> 8) & 0xFF) / 255.0f,
        (color & 0xFF) / 255.0f
    };
    bgfx::setUniform(g_u_color, colorF);

    /* params: x=useTexture(0), y=useLighting(1) */
    float params[4] = { 0.0f, 1.0f, 0.0f, 0.0f };
    bgfx::setUniform(g_u_params, params);

    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                 | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_CULL_CW);
    bgfx::submit(EngineContext::VIEW_3D, g_program3d);
}

void engine3d_draw_mesh_textured(EngineContext* ctx, EngineMesh mesh, EngineTexture tex) {
    if (!ctx || !ctx->initialized) return;
    if (mesh.idx >= 256 || !g_meshes[mesh.idx].valid) return;

    bgfx::setTransform(ctx->modelMtx);
    bgfx::setVertexBuffer(0, g_meshes[mesh.idx].vbh);
    bgfx::setIndexBuffer(g_meshes[mesh.idx].ibh);

    /* 흰색 */
    float colorF[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    bgfx::setUniform(g_u_color, colorF);

    /* params: x=useTexture(1), y=useLighting(1) */
    float params[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
    bgfx::setUniform(g_u_params, params);

    /* 텍스처 바인딩 */
    bgfx::TextureHandle th = { tex.idx };
    bgfx::setTexture(0, g_s_texColor, th);

    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                 | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_CULL_CW);
    bgfx::submit(EngineContext::VIEW_3D, g_program3d);
}

void engine3d_end(EngineContext* ctx) {
    /* frame()은 engine_end_frame에서 호출됨 */
}
