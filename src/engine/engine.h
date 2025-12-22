#ifndef ENGINE_H
#define ENGINE_H

#include <stdint.h>
#include <stdbool.h>

/* DLL Export/Import */
#ifdef _WIN32
    #ifdef ENGINE_EXPORTS
        #define ENGINE_API __declspec(dllexport)
    #else
        #define ENGINE_API __declspec(dllimport)
    #endif
#else
    #define ENGINE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Engine Context
 * ============================================================ */
typedef struct EngineContext EngineContext;

/* 컨텍스트 생성/해제/리사이즈 */
ENGINE_API EngineContext* engine_create(int width, int height);
ENGINE_API void engine_destroy(EngineContext* ctx);
ENGINE_API bool engine_resize(EngineContext* ctx, int width, int height);

/* 프레임 시작/종료 */
ENGINE_API void engine_begin_frame(EngineContext* ctx);
ENGINE_API void engine_end_frame(EngineContext* ctx);

/* 프레임버퍼 접근 */
ENGINE_API uint8_t* engine_get_pixels(EngineContext* ctx);
ENGINE_API int engine_get_width(EngineContext* ctx);
ENGINE_API int engine_get_height(EngineContext* ctx);
ENGINE_API uint32_t engine_get_frame_number(EngineContext* ctx);

/* ============================================================
 * 렌더링 API (SDL 래핑)
 * ============================================================ */

/* 색상 설정 */
ENGINE_API void engine_set_color(EngineContext* ctx, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* 화면 클리어 */
ENGINE_API void engine_clear(EngineContext* ctx);

/* 기본 도형 */
ENGINE_API void engine_draw_point(EngineContext* ctx, int x, int y);
ENGINE_API void engine_draw_line(EngineContext* ctx, int x1, int y1, int x2, int y2);
ENGINE_API void engine_draw_rect(EngineContext* ctx, int x, int y, int w, int h);
ENGINE_API void engine_fill_rect(EngineContext* ctx, int x, int y, int w, int h);

/* 유틸리티 */
ENGINE_API float engine_get_time(EngineContext* ctx);

/* ============================================================
 * 입력 API
 * ============================================================ */
#define ENGINE_MOUSE_LEFT   0
#define ENGINE_MOUSE_RIGHT  1
#define ENGINE_MOUSE_MIDDLE 2

ENGINE_API void engine_set_mouse_position(EngineContext* ctx, int x, int y);
ENGINE_API void engine_set_mouse_button(EngineContext* ctx, int button, bool pressed);
ENGINE_API int engine_get_mouse_x(EngineContext* ctx);
ENGINE_API int engine_get_mouse_y(EngineContext* ctx);
ENGINE_API bool engine_get_mouse_button(EngineContext* ctx, int button);

/* ============================================================
 * Window API (SDL 윈도우 관리)
 * ============================================================ */
typedef struct EngineWindow EngineWindow;

ENGINE_API EngineWindow* engine_window_create(int width, int height, const char* title);
ENGINE_API void engine_window_destroy(EngineWindow* win);
ENGINE_API bool engine_window_resize(EngineWindow* win, int width, int height);
ENGINE_API void engine_window_present(EngineWindow* win, EngineContext* ctx);
ENGINE_API bool engine_window_poll_events(EngineWindow* win, EngineContext* ctx);
ENGINE_API bool engine_window_should_close(EngineWindow* win);

/* Context-Window 연결 (3D API에서 사용) */
ENGINE_API void engine_bind_window(EngineContext* ctx, EngineWindow* win);
ENGINE_API EngineWindow* engine_get_window(EngineContext* ctx);

/* ============================================================
 * bgfx 래퍼 API (Editor에서 사용)
 * ============================================================ */

/* bgfx 초기화/종료 */
ENGINE_API bool engine_bgfx_init(void* nativeWindowHandle, int width, int height);
ENGINE_API void engine_bgfx_shutdown(void);
ENGINE_API void engine_bgfx_reset(int width, int height);
ENGINE_API uint32_t engine_bgfx_frame(void);
ENGINE_API const char* engine_bgfx_get_renderer_name(void);

/* bgfx 뷰 설정 */
ENGINE_API void engine_bgfx_set_view_clear(uint8_t viewId, uint32_t rgba, float depth);
ENGINE_API void engine_bgfx_set_view_rect(uint8_t viewId, int x, int y, int w, int h);
ENGINE_API void engine_bgfx_touch(uint8_t viewId);

/* bgfx 텍스처 */
ENGINE_API uint16_t engine_bgfx_create_texture(int width, int height);
ENGINE_API void engine_bgfx_update_texture(uint16_t handle, int width, int height, const void* data);
ENGINE_API void engine_bgfx_destroy_texture(uint16_t handle);

/* ImGui 컨텍스트 공유 (Editor에서 호출) */
ENGINE_API void engine_imgui_set_context(void* ctx);

/* ============================================================
 * 3D 렌더링 API (bgfx 래핑)
 * ============================================================ */

/* 핸들 타입 (내부적으로 bgfx 핸들 사용) */
typedef struct { uint16_t idx; } EngineMesh;
typedef struct { uint16_t idx; } EngineShader;
typedef struct { uint16_t idx; } EngineTexture;
typedef struct { uint16_t idx; } EngineUniform;

#define ENGINE_INVALID_HANDLE { UINT16_MAX }

/* 뷰/카메라 설정 */
ENGINE_API void engine3d_set_view(EngineContext* ctx,
    float eyeX, float eyeY, float eyeZ,
    float atX, float atY, float atZ,
    float upX, float upY, float upZ);

ENGINE_API void engine3d_set_projection(EngineContext* ctx,
    float fovY, float aspect, float nearZ, float farZ);

ENGINE_API void engine3d_set_ortho(EngineContext* ctx,
    float left, float right, float bottom, float top, float nearZ, float farZ);

/* 변환 행렬 */
ENGINE_API void engine3d_set_transform(EngineContext* ctx,
    float posX, float posY, float posZ,
    float rotX, float rotY, float rotZ,
    float scaleX, float scaleY, float scaleZ);

ENGINE_API void engine3d_set_transform_matrix(EngineContext* ctx, const float* mtx);

/* 메시 생성/삭제 */
ENGINE_API EngineMesh engine3d_create_mesh(
    const float* vertices, uint32_t vertexCount, uint32_t vertexStride,
    const uint16_t* indices, uint32_t indexCount);

ENGINE_API void engine3d_destroy_mesh(EngineMesh mesh);

/* 내장 메시 */
ENGINE_API EngineMesh engine3d_create_cube(float size);
ENGINE_API EngineMesh engine3d_create_plane(float width, float height);

/* 텍스처 */
ENGINE_API EngineTexture engine3d_create_texture(int width, int height, const void* data);
ENGINE_API void engine3d_destroy_texture(EngineTexture tex);

/* 렌더링 */
ENGINE_API void engine3d_begin(EngineContext* ctx);
ENGINE_API void engine3d_clear(EngineContext* ctx, uint32_t rgba, float depth);
ENGINE_API void engine3d_draw_mesh(EngineContext* ctx, EngineMesh mesh, uint32_t color);
ENGINE_API void engine3d_draw_mesh_textured(EngineContext* ctx, EngineMesh mesh, EngineTexture tex);
ENGINE_API void engine3d_end(EngineContext* ctx);

#ifdef __cplusplus
}
#endif

#endif /* ENGINE_H */
