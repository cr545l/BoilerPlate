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

    /* 뷰 ID */
    static const uint8_t VIEW_2D = 0;
};

static bool g_sdl_initialized = false;
static bool g_bgfx_initialized = false;
static bool g_bgfx_external = false;  /* 외부에서 초기화됨 (Editor 등) */
static int g_bgfx_ref_count = 0;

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

    return true;
}

void engine_bgfx_shutdown(void) {
    if (!g_bgfx_initialized || !g_bgfx_external) return;

    g_bgfx_ref_count--;
    if (g_bgfx_ref_count <= 0) {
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

void engine_draw_point(EngineContext* ctx, int x, int y) {
    (void)ctx; (void)x; (void)y;
}

void engine_draw_line(EngineContext* ctx, int x1, int y1, int x2, int y2) {
    (void)ctx; (void)x1; (void)y1; (void)x2; (void)y2;
}

void engine_draw_rect(EngineContext* ctx, int x, int y, int w, int h) {
    (void)ctx; (void)x; (void)y; (void)w; (void)h;
}

void engine_fill_rect(EngineContext* ctx, int x, int y, int w, int h) {
    (void)ctx; (void)x; (void)y; (void)w; (void)h;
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
        if (bgfx::isValid(win->texture)) bgfx::destroy(win->texture);
        if (bgfx::isValid(win->vbh)) bgfx::destroy(win->vbh);
        if (bgfx::isValid(win->ibh)) bgfx::destroy(win->ibh);
        if (bgfx::isValid(win->program)) bgfx::destroy(win->program);
        if (bgfx::isValid(win->s_texColor)) bgfx::destroy(win->s_texColor);

        g_bgfx_ref_count--;

        /* 마지막 참조일 때 bgfx 종료 (외부 초기화된 경우 제외) */
        if (g_bgfx_ref_count <= 0 && g_bgfx_initialized && !g_bgfx_external) {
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
