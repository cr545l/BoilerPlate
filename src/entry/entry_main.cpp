#include <cstdio>

#include "../engine/engine.h"
#include "../usercode/usercode.h"

int main(int argc, char* argv[]) {
    printf("[Entry] Starting...\n");

    const int WIDTH = 800;
    const int HEIGHT = 600;

    EngineWindow* window = engine_window_create(WIDTH, HEIGHT, "Game");
    if (!window) {
        fprintf(stderr, "[Entry] Window creation failed\n");
        return -1;
    }

    EngineContext* ctx = engine_create(WIDTH, HEIGHT);
    if (!ctx) {
        fprintf(stderr, "[Entry] Engine creation failed\n");
        engine_window_destroy(window);
        return -1;
    }

    /* 3D API를 위해 Context와 Window 연결 */
    engine_bind_window(ctx, window);

    usercode_init(ctx);

    printf("[Entry] Running (%dx%d)\n", WIDTH, HEIGHT);

    float last_time = engine_get_time(ctx);

    while (engine_window_poll_events(window, ctx)) {
        engine_begin_frame(ctx);

        float current_time = engine_get_time(ctx);
        float delta_time = current_time - last_time;
        last_time = current_time;

        usercode_update(ctx, delta_time);
        usercode_render(ctx);

        engine_end_frame(ctx);

        engine_window_present(window, ctx);
    }

    printf("[Entry] Shutting down\n");

    usercode_shutdown(ctx);
    engine_destroy(ctx);
    engine_window_destroy(window);

    return 0;
}
