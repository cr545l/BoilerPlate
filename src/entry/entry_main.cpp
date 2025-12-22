#include <cstdio>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "../engine/engine.h"
#include "../usercode/usercode.h"

/* ============================================================
 * Entry.exe - 단일 프로세스 실행
 *
 * UserCode DLL을 직접 로드하여 실행합니다.
 * Editor와 달리 child process 분리 없이 단일 프로세스로 동작합니다.
 * ============================================================ */

int main(int argc, char* argv[]) {
    printf("[Entry] Starting...\n");

    SDL_SetMainReady();

    const int WIDTH = 800;
    const int HEIGHT = 600;

    /* SDL 윈도우 생성 */
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "[Entry] SDL init failed: %s\n", SDL_GetError());
        return -1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Game",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        WIDTH, HEIGHT,
        SDL_WINDOW_SHOWN
    );

    if (!window) {
        fprintf(stderr, "[Entry] Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        return -1;
    }

    SDL_Renderer* windowRenderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!windowRenderer) {
        fprintf(stderr, "[Entry] Renderer creation failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    /* Engine 컨텍스트 생성 (오프스크린 렌더링용) */
    EngineContext* ctx = engine_create(WIDTH, HEIGHT);
    if (!ctx) {
        fprintf(stderr, "[Entry] Engine creation failed\n");
        SDL_DestroyRenderer(windowRenderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    /* 텍스처 생성 (Engine 렌더링 결과를 윈도우에 표시) */
    SDL_Texture* texture = SDL_CreateTexture(
        windowRenderer,
        SDL_PIXELFORMAT_RGBA32,
        SDL_TEXTUREACCESS_STREAMING,
        WIDTH, HEIGHT
    );

    /* UserCode 초기화 */
    usercode_init(ctx);

    printf("[Entry] Running (%dx%d)\n", WIDTH, HEIGHT);

    bool running = true;
    float last_time = engine_get_time(ctx);

    while (running) {
        /* 이벤트 처리 */
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            }
            if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) {
                running = false;
            }
        }

        /* 프레임 렌더링 */
        engine_begin_frame(ctx);

        float current_time = engine_get_time(ctx);
        float delta_time = current_time - last_time;
        last_time = current_time;

        usercode_update(ctx, delta_time);
        usercode_render(ctx);

        engine_end_frame(ctx);

        /* Engine 렌더링 결과를 텍스처에 복사 */
        SDL_UpdateTexture(texture, nullptr, engine_get_pixels(ctx), WIDTH * 4);

        /* 윈도우에 표시 */
        SDL_RenderClear(windowRenderer);
        SDL_RenderCopy(windowRenderer, texture, nullptr, nullptr);
        SDL_RenderPresent(windowRenderer);

        SDL_Delay(16);
    }

    printf("[Entry] Shutting down\n");

    usercode_shutdown(ctx);
    engine_destroy(ctx);

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(windowRenderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
