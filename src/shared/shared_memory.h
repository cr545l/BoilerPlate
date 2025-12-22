#ifndef SHARED_MEMORY_H
#define SHARED_MEMORY_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * 공유 메모리 설정
 * ============================================================ */
#define SHM_INPUT_BUFFER_SIZE  (64 * 1024)         /* 64KB: Host -> Client */
#define SHM_OUTPUT_BUFFER_SIZE (40 * 1024 * 1024)  /* 40MB: Client -> Host (4K support) */

/* 최대 프레임 크기 (텍스처 할당용) */
#define SHM_MAX_WIDTH  3840
#define SHM_MAX_HEIGHT 2160

#define SHM_NAME           "Engine_SharedMemory"
#define SHM_MUTEX_NAME     "Engine_Mutex"
#define SHM_EVENT_READY    "Engine_FrameReady"
#define SHM_EVENT_CONSUMED "Engine_FrameConsumed"

/* ============================================================
 * 공유 메모리 레이아웃
 *
 * ┌──────────────────────────────────────┐
 * │ SharedMemoryHeader                   │
 * ├──────────────────────────────────────┤
 * │ input_buffer[64KB]  (Host→Client)    │  ← 입력 데이터
 * ├──────────────────────────────────────┤
 * │ output_buffer[8MB]  (Client→Host)    │  ← 프레임 데이터
 * └──────────────────────────────────────┘
 * ============================================================ */

typedef struct {
    /* 제어 플래그 */
    bool should_exit;
    bool should_pause;

    /* 버퍼 사용량 */
    uint32_t input_size;
    uint32_t output_size;

    /* 프레임 정보 */
    uint32_t frame_number;
    uint32_t frame_width;
    uint32_t frame_height;
} SharedMemoryHeader;

typedef struct {
    SharedMemoryHeader header;
    uint8_t input_buffer[SHM_INPUT_BUFFER_SIZE];
    uint8_t output_buffer[SHM_OUTPUT_BUFFER_SIZE];
} SharedMemoryData;

/* 공유 메모리 핸들 */
typedef struct {
    void* map_file;
    void* mutex;
    void* event_ready;
    void* event_consumed;
    SharedMemoryData* data;
    bool is_host;
} SharedMemory;

/* ============================================================
 * 기본 API
 * ============================================================ */
bool shm_create_host(SharedMemory* shm);
bool shm_connect_client(SharedMemory* shm);
void shm_disconnect(SharedMemory* shm);

bool shm_lock(SharedMemory* shm, uint32_t timeout_ms);
void shm_unlock(SharedMemory* shm);

void shm_signal_frame_ready(SharedMemory* shm);
bool shm_wait_frame_ready(SharedMemory* shm, uint32_t timeout_ms);
void shm_signal_frame_consumed(SharedMemory* shm);
bool shm_wait_frame_consumed(SharedMemory* shm, uint32_t timeout_ms);

/* ============================================================
 * IPC 버퍼 접근 API
 * ============================================================ */

/* Host -> Client 입력 버퍼 */
uint8_t* shm_get_input_buffer(SharedMemory* shm);
uint32_t shm_get_input_size(SharedMemory* shm);
void shm_set_input_size(SharedMemory* shm, uint32_t size);

/* Client -> Host 출력 버퍼 */
uint8_t* shm_get_output_buffer(SharedMemory* shm);
uint32_t shm_get_output_size(SharedMemory* shm);
void shm_set_output_size(SharedMemory* shm, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif /* SHARED_MEMORY_H */
