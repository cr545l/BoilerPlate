#include "engine.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <stdlib.h>
#include <string.h>

struct EngineContext {
    SDL_Surface* surface;
    SDL_Renderer* renderer;
    int width;
    int height;
    uint32_t frame_number;
    uint32_t start_ticks;
    bool initialized;
};

static bool g_sdl_initialized = false;

EngineContext* engine_create(int width, int height) {
    /* SDL 초기화 (최초 1회) */
    if (!g_sdl_initialized) {
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) < 0) {
            return NULL;
        }
        g_sdl_initialized = true;
    }

    EngineContext* ctx = (EngineContext*)calloc(1, sizeof(EngineContext));
    if (!ctx) return NULL;

    ctx->width = width;
    ctx->height = height;
    ctx->frame_number = 0;
    ctx->start_ticks = SDL_GetTicks();

    /* 소프트웨어 렌더링용 Surface 생성 */
    ctx->surface = SDL_CreateRGBSurfaceWithFormat(
        0, width, height, 32, SDL_PIXELFORMAT_RGBA32
    );
    if (!ctx->surface) {
        free(ctx);
        return NULL;
    }

    ctx->renderer = SDL_CreateSoftwareRenderer(ctx->surface);
    if (!ctx->renderer) {
        SDL_FreeSurface(ctx->surface);
        free(ctx);
        return NULL;
    }

    ctx->initialized = true;
    return ctx;
}

void engine_destroy(EngineContext* ctx) {
    if (!ctx) return;

    if (ctx->renderer) {
        SDL_DestroyRenderer(ctx->renderer);
    }
    if (ctx->surface) {
        SDL_FreeSurface(ctx->surface);
    }
    free(ctx);
}

void engine_begin_frame(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;
    ctx->frame_number++;
}

void engine_end_frame(EngineContext* ctx) {
    if (!ctx || !ctx->initialized) return;
    /* 현재는 특별한 작업 없음 */
}

uint8_t* engine_get_pixels(EngineContext* ctx) {
    if (!ctx || !ctx->surface) return NULL;
    return (uint8_t*)ctx->surface->pixels;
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
    if (!ctx || !ctx->renderer) return;
    SDL_SetRenderDrawColor(ctx->renderer, r, g, b, a);
}

void engine_clear(EngineContext* ctx) {
    if (!ctx || !ctx->renderer) return;
    SDL_RenderClear(ctx->renderer);
}

void engine_draw_point(EngineContext* ctx, int x, int y) {
    if (!ctx || !ctx->renderer) return;
    SDL_RenderDrawPoint(ctx->renderer, x, y);
}

void engine_draw_line(EngineContext* ctx, int x1, int y1, int x2, int y2) {
    if (!ctx || !ctx->renderer) return;
    SDL_RenderDrawLine(ctx->renderer, x1, y1, x2, y2);
}

void engine_draw_rect(EngineContext* ctx, int x, int y, int w, int h) {
    if (!ctx || !ctx->renderer) return;
    SDL_Rect rect = { x, y, w, h };
    SDL_RenderDrawRect(ctx->renderer, &rect);
}

void engine_fill_rect(EngineContext* ctx, int x, int y, int w, int h) {
    if (!ctx || !ctx->renderer) return;
    SDL_Rect rect = { x, y, w, h };
    SDL_RenderFillRect(ctx->renderer, &rect);
}

float engine_get_time(EngineContext* ctx) {
    if (!ctx) return 0.0f;
    return (SDL_GetTicks() - ctx->start_ticks) / 1000.0f;
}
