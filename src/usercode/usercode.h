#ifndef USERCODE_H
#define USERCODE_H

#include "../engine/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef USERCODE_EXPORTS
    #define USERCODE_API __declspec(dllexport)
#else
    #define USERCODE_API __declspec(dllimport)
#endif

/* ============================================================
 * UserCode DLL 인터페이스
 *
 * 유저는 이 함수들을 구현하여 렌더링 로직을 작성합니다.
 * Editor/Entry에서 이 DLL을 로드하여 호출합니다.
 * ============================================================ */

/* 초기화 (최초 1회 호출) */
USERCODE_API void usercode_init(EngineContext* ctx);

/* 매 프레임 호출 */
USERCODE_API void usercode_update(EngineContext* ctx, float delta_time);

/* 렌더링 (매 프레임 호출) */
USERCODE_API void usercode_render(EngineContext* ctx);

/* 종료 시 호출 */
USERCODE_API void usercode_shutdown(EngineContext* ctx);

#ifdef __cplusplus
}
#endif

#endif /* USERCODE_H */
