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

#ifdef __cplusplus
}
#endif

#endif /* ENGINE_H */
