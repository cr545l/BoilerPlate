#define USERCODE_EXPORTS
#include "usercode.h"
#include <cmath>

/* ============================================================
 * 샘플 유저 코드
 * - Engine API를 사용하여 렌더링
 * ============================================================ */

void usercode_init(EngineContext* ctx) {
    /* 초기화 로직 */
}

void usercode_update(EngineContext* ctx, float delta_time) {
    /* 업데이트 로직 */
}

void usercode_render(EngineContext* ctx) {
    int width = engine_get_width(ctx);
    int height = engine_get_height(ctx);
    float t = engine_get_time(ctx);

    /* 배경 */
    engine_set_color(ctx, 20, 25, 35, 255);
    engine_clear(ctx);

    /* 그리드 */
    engine_set_color(ctx, 40, 45, 55, 255);
    for (int x = 0; x < width; x += 32) {
        engine_draw_line(ctx, x, 0, x, height);
    }
    for (int y = 0; y < height; y += 32) {
        engine_draw_line(ctx, 0, y, width, y);
    }

    /* 회전하는 사각형들 */
    int cx = width / 2;
    int cy = height / 2;

    for (int i = 0; i < 8; i++) {
        float angle = t + i * (3.14159f / 4);
        float radius = 80.0f + sinf(t * 2 + i) * 30.0f;

        int x = cx + (int)(cosf(angle) * radius) - 20;
        int y = cy + (int)(sinf(angle) * radius) - 20;

        int r = (int)((sinf(t + i * 0.5f) + 1) * 100 + 55);
        int g = (int)((sinf(t + i * 0.5f + 2.0f) + 1) * 100 + 55);
        int b = (int)((sinf(t + i * 0.5f + 4.0f) + 1) * 100 + 55);

        engine_set_color(ctx, r, g, b, 255);
        engine_fill_rect(ctx, x, y, 40, 40);
    }

    /* 중앙 원 (선으로 근사) */
    engine_set_color(ctx, 100, 180, 255, 255);
    int px = cx + 50, py = cy;
    for (int i = 1; i <= 32; i++) {
        float a = (i / 32.0f) * 2 * 3.14159f;
        int nx = cx + (int)(cosf(a) * 50);
        int ny = cy + (int)(sinf(a) * 50);
        engine_draw_line(ctx, px, py, nx, ny);
        px = nx;
        py = ny;
    }

    /* 테두리 */
    engine_set_color(ctx, 80, 120, 200, 255);
    engine_draw_rect(ctx, 2, 2, width - 4, height - 4);

    /* 마우스를 따라다니는 사각형 */
    int mx = engine_get_mouse_x(ctx);
    int my = engine_get_mouse_y(ctx);
    bool pressed = engine_get_mouse_button(ctx, ENGINE_MOUSE_LEFT);

    if (pressed) {
        engine_set_color(ctx, 255, 100, 100, 255);
    } else {
        engine_set_color(ctx, 255, 255, 100, 255);
    }
    engine_fill_rect(ctx, mx - 15, my - 15, 30, 30);

    engine_set_color(ctx, 255, 255, 255, 255);
    engine_draw_rect(ctx, mx - 15, my - 15, 30, 30);
}

void usercode_shutdown(EngineContext* ctx) {
    /* 정리 로직 */
}
