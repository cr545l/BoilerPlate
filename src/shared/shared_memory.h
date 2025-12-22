#ifndef SHARED_MEMORY_H
#define SHARED_MEMORY_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 공유 메모리 설정 */
#define SHM_MAX_WIDTH  1920
#define SHM_MAX_HEIGHT 1080
#define SHM_PIXEL_BUFFER_SIZE (SHM_MAX_WIDTH * SHM_MAX_HEIGHT * 4)

#define SHM_NAME           "Engine_SharedFrameBuffer"
#define SHM_MUTEX_NAME     "Engine_FrameMutex"
#define SHM_EVENT_READY    "Engine_FrameReady"
#define SHM_EVENT_CONSUMED "Engine_FrameConsumed"

/* 렌더러 상태 */
typedef enum {
    RENDERER_INITIALIZING = 0,
    RENDERER_RUNNING = 1,
    RENDERER_PAUSED = 2,
    RENDERER_ERROR = 3,
    RENDERER_SHUTDOWN = 4
} RendererStatus;

/* 공유 메모리 데이터 구조체 */
typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t frame_number;
    RendererStatus status;

    char error_message[256];

    bool should_exit;
    bool should_pause;

    /* 입력 상태 (Host -> Client) */
    int32_t mouse_x;
    int32_t mouse_y;
    bool mouse_buttons[3];

    uint8_t pixels[SHM_PIXEL_BUFFER_SIZE];
} SharedFrameData;

/* 공유 메모리 핸들 */
typedef struct {
    void* map_file;
    void* mutex;
    void* event_ready;
    void* event_consumed;
    SharedFrameData* data;
    bool is_host;
} SharedMemory;

/* API 함수들 */
bool shm_create_host(SharedMemory* shm);
bool shm_connect_client(SharedMemory* shm);
void shm_disconnect(SharedMemory* shm);

bool shm_lock(SharedMemory* shm, uint32_t timeout_ms);
void shm_unlock(SharedMemory* shm);

void shm_signal_frame_ready(SharedMemory* shm);
bool shm_wait_frame_ready(SharedMemory* shm, uint32_t timeout_ms);
void shm_signal_frame_consumed(SharedMemory* shm);
bool shm_wait_frame_consumed(SharedMemory* shm, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* SHARED_MEMORY_H */
