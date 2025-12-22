#include "shared_memory.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <stdio.h>
#include <string.h>

bool shm_create_host(SharedMemory* shm) {
#ifdef _WIN32
    memset(shm, 0, sizeof(SharedMemory));
    shm->is_host = true;

    /* 공유 메모리 생성 */
    shm->map_file = CreateFileMappingA(
        INVALID_HANDLE_VALUE,
        NULL,
        PAGE_READWRITE,
        0,
        sizeof(SharedMemoryData),
        SHM_NAME
    );

    if (!shm->map_file) {
        fprintf(stderr, "[Host] CreateFileMapping failed: %lu\n", GetLastError());
        return false;
    }

    shm->data = (SharedMemoryData*)MapViewOfFile(
        shm->map_file,
        FILE_MAP_ALL_ACCESS,
        0, 0,
        sizeof(SharedMemoryData)
    );

    if (!shm->data) {
        fprintf(stderr, "[Host] MapViewOfFile failed: %lu\n", GetLastError());
        CloseHandle(shm->map_file);
        shm->map_file = NULL;
        return false;
    }

    /* 초기화 */
    memset(shm->data, 0, sizeof(SharedMemoryData));
    shm->data->header.frame_width = 640;
    shm->data->header.frame_height = 480;

    /* 동기화 객체 생성 */
    shm->mutex = CreateMutexA(NULL, FALSE, SHM_MUTEX_NAME);
    shm->event_ready = CreateEventA(NULL, FALSE, FALSE, SHM_EVENT_READY);
    shm->event_consumed = CreateEventA(NULL, FALSE, TRUE, SHM_EVENT_CONSUMED);

    if (!shm->mutex || !shm->event_ready || !shm->event_consumed) {
        fprintf(stderr, "[Host] Sync objects creation failed: %lu\n", GetLastError());
        shm_disconnect(shm);
        return false;
    }

    printf("[Host] Shared memory created (%zu bytes)\n", sizeof(SharedMemoryData));
    return true;
#else
    fprintf(stderr, "Platform not supported\n");
    return false;
#endif
}

bool shm_connect_client(SharedMemory* shm) {
#ifdef _WIN32
    memset(shm, 0, sizeof(SharedMemory));
    shm->is_host = false;

    /* 기존 공유 메모리 열기 */
    shm->map_file = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, SHM_NAME);

    if (!shm->map_file) {
        fprintf(stderr, "[Client] OpenFileMapping failed: %lu\n", GetLastError());
        return false;
    }

    shm->data = (SharedMemoryData*)MapViewOfFile(
        shm->map_file,
        FILE_MAP_ALL_ACCESS,
        0, 0,
        sizeof(SharedMemoryData)
    );

    if (!shm->data) {
        fprintf(stderr, "[Client] MapViewOfFile failed: %lu\n", GetLastError());
        CloseHandle(shm->map_file);
        shm->map_file = NULL;
        return false;
    }

    /* 동기화 객체 열기 */
    shm->mutex = OpenMutexA(SYNCHRONIZE, FALSE, SHM_MUTEX_NAME);
    shm->event_ready = OpenEventA(EVENT_ALL_ACCESS, FALSE, SHM_EVENT_READY);
    shm->event_consumed = OpenEventA(EVENT_ALL_ACCESS, FALSE, SHM_EVENT_CONSUMED);

    if (!shm->mutex || !shm->event_ready || !shm->event_consumed) {
        fprintf(stderr, "[Client] Sync objects open failed: %lu\n", GetLastError());
        shm_disconnect(shm);
        return false;
    }

    printf("[Client] Connected to shared memory\n");
    return true;
#else
    fprintf(stderr, "Platform not supported\n");
    return false;
#endif
}

void shm_disconnect(SharedMemory* shm) {
#ifdef _WIN32
    if (shm->data) {
        UnmapViewOfFile(shm->data);
        shm->data = NULL;
    }
    if (shm->map_file) {
        CloseHandle(shm->map_file);
        shm->map_file = NULL;
    }
    if (shm->mutex) {
        CloseHandle(shm->mutex);
        shm->mutex = NULL;
    }
    if (shm->event_ready) {
        CloseHandle(shm->event_ready);
        shm->event_ready = NULL;
    }
    if (shm->event_consumed) {
        CloseHandle(shm->event_consumed);
        shm->event_consumed = NULL;
    }
#endif
}

bool shm_lock(SharedMemory* shm, uint32_t timeout_ms) {
#ifdef _WIN32
    if (!shm->mutex) return false;
    return WaitForSingleObject(shm->mutex, timeout_ms) == WAIT_OBJECT_0;
#else
    return false;
#endif
}

void shm_unlock(SharedMemory* shm) {
#ifdef _WIN32
    if (shm->mutex) {
        ReleaseMutex(shm->mutex);
    }
#endif
}

void shm_signal_frame_ready(SharedMemory* shm) {
#ifdef _WIN32
    if (shm->event_ready) {
        SetEvent(shm->event_ready);
    }
#endif
}

bool shm_wait_frame_ready(SharedMemory* shm, uint32_t timeout_ms) {
#ifdef _WIN32
    if (!shm->event_ready) return false;
    return WaitForSingleObject(shm->event_ready, timeout_ms) == WAIT_OBJECT_0;
#else
    return false;
#endif
}

void shm_signal_frame_consumed(SharedMemory* shm) {
#ifdef _WIN32
    if (shm->event_consumed) {
        SetEvent(shm->event_consumed);
    }
#endif
}

bool shm_wait_frame_consumed(SharedMemory* shm, uint32_t timeout_ms) {
#ifdef _WIN32
    if (!shm->event_consumed) return false;
    return WaitForSingleObject(shm->event_consumed, timeout_ms) == WAIT_OBJECT_0;
#else
    return false;
#endif
}

/* ============================================================
 * IPC 버퍼 접근 API
 * ============================================================ */

uint8_t* shm_get_input_buffer(SharedMemory* shm) {
    return shm && shm->data ? shm->data->input_buffer : NULL;
}

uint32_t shm_get_input_size(SharedMemory* shm) {
    return shm && shm->data ? shm->data->header.input_size : 0;
}

void shm_set_input_size(SharedMemory* shm, uint32_t size) {
    if (shm && shm->data) {
        shm->data->header.input_size = size;
    }
}

uint8_t* shm_get_output_buffer(SharedMemory* shm) {
    return shm && shm->data ? shm->data->output_buffer : NULL;
}

uint32_t shm_get_output_size(SharedMemory* shm) {
    return shm && shm->data ? shm->data->header.output_size : 0;
}

void shm_set_output_size(SharedMemory* shm, uint32_t size) {
    if (shm && shm->data) {
        shm->data->header.output_size = size;
    }
}
