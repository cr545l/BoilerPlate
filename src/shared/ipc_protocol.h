#ifndef IPC_PROTOCOL_H
#define IPC_PROTOCOL_H

#include "shared_memory.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * IPC 프로토콜 (바이너리 구조체 기반)
 *
 * Input Buffer (Host -> Client):
 *   [InputData 구조체] - 마우스 좌표, 버튼 상태
 *
 * Output Buffer (Client -> Host):
 *   [OutputHeader] + [pixels] - 프레임 메타데이터 + 픽셀 데이터
 * ============================================================ */

/* 입력 상태 구조체 */
typedef struct {
    int32_t mouse_x;
    int32_t mouse_y;
    bool mouse_buttons[3];
    /* 키보드는 추후 확장 */
} IpcInputState;

/* 출력 상태 구조체 */
typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t frame_number;
    const uint8_t* pixels;  /* 읽기 전용 포인터 */
    uint32_t pixels_size;
} IpcOutputState;

/* ============================================================
 * Host API (Editor에서 사용)
 * ============================================================ */

/* 입력 데이터를 input_buffer에 쓰기 */
bool ipc_write_input(SharedMemory* shm, const IpcInputState* input);

/* output_buffer에서 프레임 데이터 읽기 */
bool ipc_read_output(SharedMemory* shm, IpcOutputState* output);

/* ============================================================
 * Client API (Worker에서 사용)
 * ============================================================ */

/* input_buffer에서 입력 데이터 읽기 */
bool ipc_read_input(SharedMemory* shm, IpcInputState* input);

/* 프레임 데이터를 output_buffer에 쓰기 */
bool ipc_write_output(SharedMemory* shm, uint32_t width, uint32_t height,
                      uint32_t frame_number, const uint8_t* pixels);

#ifdef __cplusplus
}
#endif

#endif /* IPC_PROTOCOL_H */
