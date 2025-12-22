#include "ipc_protocol.h"
#include <string.h>

/* ============================================================
 * 바이너리 프로토콜 구조
 *
 * Input Buffer Layout:
 * [InputData 구조체] - 직접 매핑
 *
 * Output Buffer Layout:
 * [OutputHeader] + [pixels...]
 * ============================================================ */

typedef struct {
    int32_t mouse_x;
    int32_t mouse_y;
    uint8_t mouse_buttons[3];
    uint8_t _padding;
} InputData;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t frame_number;
    uint32_t pixels_size;
    /* pixels 데이터는 이 헤더 바로 뒤에 위치 */
} OutputHeader;

/* ============================================================
 * Host API (Editor에서 사용)
 * ============================================================ */

bool ipc_write_input(SharedMemory* shm, const IpcInputState* input) {
    if (!shm || !input) return false;

    uint8_t* buf = shm_get_input_buffer(shm);
    if (!buf) return false;

    /* 직접 구조체 매핑 (zero-copy write) */
    InputData* data = (InputData*)buf;
    data->mouse_x = input->mouse_x;
    data->mouse_y = input->mouse_y;
    data->mouse_buttons[0] = input->mouse_buttons[0] ? 1 : 0;
    data->mouse_buttons[1] = input->mouse_buttons[1] ? 1 : 0;
    data->mouse_buttons[2] = input->mouse_buttons[2] ? 1 : 0;

    shm_set_input_size(shm, sizeof(InputData));
    return true;
}

bool ipc_read_output(SharedMemory* shm, IpcOutputState* output) {
    if (!shm || !output) return false;

    uint8_t* buf = shm_get_output_buffer(shm);
    uint32_t size = shm_get_output_size(shm);
    if (!buf || size < sizeof(OutputHeader)) return false;

    memset(output, 0, sizeof(IpcOutputState));

    /* 직접 구조체 매핑 (zero-copy read) */
    OutputHeader* header = (OutputHeader*)buf;
    output->width = header->width;
    output->height = header->height;
    output->frame_number = header->frame_number;
    output->pixels_size = header->pixels_size;

    /* 픽셀 데이터 포인터 (헤더 바로 뒤) */
    if (header->pixels_size > 0) {
        output->pixels = buf + sizeof(OutputHeader);
    }

    return true;
}

/* ============================================================
 * Client API (Worker에서 사용)
 * ============================================================ */

bool ipc_read_input(SharedMemory* shm, IpcInputState* input) {
    if (!shm || !input) return false;

    uint8_t* buf = shm_get_input_buffer(shm);
    uint32_t size = shm_get_input_size(shm);
    if (!buf || size < sizeof(InputData)) {
        memset(input, 0, sizeof(IpcInputState));
        return false;
    }

    /* 직접 구조체 매핑 (zero-copy read) */
    InputData* data = (InputData*)buf;
    input->mouse_x = data->mouse_x;
    input->mouse_y = data->mouse_y;
    input->mouse_buttons[0] = data->mouse_buttons[0] != 0;
    input->mouse_buttons[1] = data->mouse_buttons[1] != 0;
    input->mouse_buttons[2] = data->mouse_buttons[2] != 0;

    return true;
}

bool ipc_write_output(SharedMemory* shm, uint32_t width, uint32_t height,
                      uint32_t frame_number, const uint8_t* pixels) {
    if (!shm) return false;

    uint8_t* buf = shm_get_output_buffer(shm);
    if (!buf) return false;

    uint32_t pixels_size = width * height * 4;

    /* 헤더 작성 */
    OutputHeader* header = (OutputHeader*)buf;
    header->width = width;
    header->height = height;
    header->frame_number = frame_number;
    header->pixels_size = pixels_size;

    /* 픽셀 데이터 복사 (헤더 바로 뒤) */
    if (pixels && pixels_size > 0) {
        memcpy(buf + sizeof(OutputHeader), pixels, pixels_size);
    }

    shm_set_output_size(shm, sizeof(OutputHeader) + pixels_size);
    return true;
}
