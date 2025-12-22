#define USERCODE_EXPORTS
#include "usercode.h"
#include <cmath>

/* ============================================================
 * 3D 렌더링 샘플 유저 코드
 * - Engine 3D API를 사용하여 회전하는 큐브 렌더링
 * ============================================================ */

static EngineMesh g_cube = ENGINE_INVALID_HANDLE;
static float g_rotation = 0.0f;

void usercode_init(EngineContext* ctx) {
    /* 큐브 메시 생성 */
    g_cube = engine3d_create_cube(1.0f);
}

void usercode_update(EngineContext* ctx, float delta_time) {
    /* 회전 업데이트 */
    g_rotation += delta_time;
}

void usercode_render(EngineContext* ctx) {
    int width = engine_get_width(ctx);
    int height = engine_get_height(ctx);
    float aspect = (float)width / (float)height;

    /* 3D 렌더링 시작 */
    engine3d_begin(ctx);

    /* 화면 클리어 (진한 파란색) */
    engine3d_clear(ctx, 0x303050FF, 1.0f);

    /* 카메라 설정 */
    engine3d_set_view(ctx,
        0.0f, 2.0f, -5.0f,   /* eye position */
        0.0f, 0.0f, 0.0f,    /* look at */
        0.0f, 1.0f, 0.0f);   /* up vector */

    engine3d_set_projection(ctx, 60.0f, aspect, 0.1f, 100.0f);

    /* 회전하는 큐브 그리기 */
    engine3d_set_transform(ctx,
        0.0f, 0.0f, 0.0f,             /* position */
        g_rotation * 0.5f, g_rotation, 0.0f,  /* rotation */
        1.0f, 1.0f, 1.0f);            /* scale */

    engine3d_draw_mesh(ctx, g_cube, 0xFF8080FF);  /* 빨간색 */

    /* 두 번째 큐브 (왼쪽) */
    engine3d_set_transform(ctx,
        -2.5f, 0.0f, 0.0f,
        -g_rotation, g_rotation * 0.7f, 0.0f,
        0.7f, 0.7f, 0.7f);

    engine3d_draw_mesh(ctx, g_cube, 0x80FF80FF);  /* 녹색 */

    /* 세 번째 큐브 (오른쪽) */
    engine3d_set_transform(ctx,
        2.5f, 0.0f, 0.0f,
        g_rotation * 1.3f, -g_rotation, 0.0f,
        0.7f, 0.7f, 0.7f);

    engine3d_draw_mesh(ctx, g_cube, 0x8080FFFF);  /* 파란색 */

    /* 3D 렌더링 종료 */
    engine3d_end(ctx);
}

void usercode_shutdown(EngineContext* ctx) {
    /* 메시 해제 */
    engine3d_destroy_mesh(g_cube);
}
