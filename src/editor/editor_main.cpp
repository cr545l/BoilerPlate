#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "../shared/shared_memory.h"
#include "../shared/ipc_protocol.h"
#include "../engine/engine.h"
#include "../usercode/usercode.h"

/* ============================================================
 * Forward declarations
 * ============================================================ */
int run_editor();
int run_worker();

/* ============================================================
 * Entry Point
 * ============================================================ */
int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--worker") == 0) {
            return run_worker();
        }
    }
    return run_editor();
}

/* ============================================================
 * Worker Process (Child Process 모드에서 사용)
 * ============================================================ */
int run_worker() {
    printf("[Worker] Starting...\n");

    SharedMemory shm;
    if (!shm_connect_client(&shm)) {
        return -1;
    }

    int width = shm.data->header.frame_width > 0 ? shm.data->header.frame_width : 640;
    int height = shm.data->header.frame_height > 0 ? shm.data->header.frame_height : 480;

    EngineContext* ctx = engine_create(width, height);
    if (!ctx) {
        fprintf(stderr, "[Worker] Engine creation failed\n");
        shm_disconnect(&shm);
        return -1;
    }

    usercode_init(ctx);

    printf("[Worker] Running (%dx%d)\n", width, height);

    float last_time = engine_get_time(ctx);
    bool running = true;

    while (running) {
        /* 제어 플래그 및 입력 읽기 */
        if (shm_lock(&shm, 1)) {
            if (shm.data->header.should_exit) {
                running = false;
            }

            /* 해상도 변경 감지 및 적용 */
            int newWidth = shm.data->header.frame_width;
            int newHeight = shm.data->header.frame_height;
            if (newWidth > 0 && newHeight > 0) {
                if (newWidth != engine_get_width(ctx) || newHeight != engine_get_height(ctx)) {
                    if (engine_resize(ctx, newWidth, newHeight)) {
                        printf("[Worker] Resized to %dx%d\n", newWidth, newHeight);
                    }
                }
            }

            /* IPC 입력 읽기 */
            IpcInputState input;
            if (ipc_read_input(&shm, &input)) {
                engine_set_mouse_position(ctx, input.mouse_x, input.mouse_y);
                engine_set_mouse_button(ctx, ENGINE_MOUSE_LEFT, input.mouse_buttons[0]);
                engine_set_mouse_button(ctx, ENGINE_MOUSE_RIGHT, input.mouse_buttons[1]);
                engine_set_mouse_button(ctx, ENGINE_MOUSE_MIDDLE, input.mouse_buttons[2]);
            }
            shm_unlock(&shm);
            if (!running) break;
        }

        shm_wait_frame_consumed(&shm, 16);

        engine_begin_frame(ctx);

        float current_time = engine_get_time(ctx);
        float delta_time = current_time - last_time;
        last_time = current_time;

        usercode_update(ctx, delta_time);
        usercode_render(ctx);

        engine_end_frame(ctx);

        /* IPC 출력 쓰기 */
        if (shm_lock(&shm, 16)) {
            ipc_write_output(&shm,
                engine_get_width(ctx),
                engine_get_height(ctx),
                engine_get_frame_number(ctx),
                engine_get_pixels(ctx));
            shm_unlock(&shm);
        }

        shm_signal_frame_ready(&shm);

#ifdef _WIN32
        Sleep(16);
#endif
    }

    printf("[Worker] Shutting down\n");

    usercode_shutdown(ctx);
    engine_destroy(ctx);
    shm_disconnect(&shm);

    return 0;
}

/* ============================================================
 * Editor UI (SDL2 + ImGui + OpenGL)
 * ============================================================ */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>

/* Child Process 관리 */
class WorkerProcessManager {
public:
    WorkerProcessManager() : m_process(nullptr), m_thread(nullptr), m_pid(0) {}
    ~WorkerProcessManager() { terminate(); }

    bool start() {
#ifdef _WIN32
        if (isRunning()) return true;

        char path[MAX_PATH];
        GetModuleFileNameA(nullptr, path, MAX_PATH);
        std::string cmd = std::string(path) + " --worker";

        STARTUPINFOA si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};

        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                           0, nullptr, nullptr, &si, &pi)) {
            fprintf(stderr, "[Editor] CreateProcess failed: %lu\n", GetLastError());
            return false;
        }

        m_process = pi.hProcess;
        m_thread = pi.hThread;
        m_pid = pi.dwProcessId;

        printf("[Editor] Worker started (PID: %u)\n", m_pid);
        return true;
#else
        return false;
#endif
    }

    bool isRunning() const {
#ifdef _WIN32
        if (!m_process) return false;
        DWORD code;
        if (GetExitCodeProcess(m_process, &code)) {
            return code == STILL_ACTIVE;
        }
        return false;
#else
        return false;
#endif
    }

    void terminate() {
#ifdef _WIN32
        if (m_process) {
            TerminateProcess(m_process, 0);
            CloseHandle(m_process);
            CloseHandle(m_thread);
            m_process = nullptr;
            m_thread = nullptr;
            m_pid = 0;
        }
#endif
    }

    uint32_t getPid() const { return m_pid; }

private:
    void* m_process;
    void* m_thread;
    uint32_t m_pid;
};

/* ============================================================
 * Resolution/Aspect Ratio Presets
 * ============================================================ */
enum class AspectMode {
    Free,           /* 자유 비율 */
    FixedRatio,     /* 고정 비율 */
    FixedResolution /* 고정 해상도 */
};

struct ResolutionPreset {
    const char* name;
    int width;
    int height;
    bool isPortrait;  /* 세로모드 여부 */
};

struct AspectRatioPreset {
    const char* name;
    float ratio;  /* width / height */
};

/* 해상도 프리셋 (가로모드) */
static const ResolutionPreset g_landscapeResolutions[] = {
    { "1920x1080 (FHD)", 1920, 1080, false },
    { "1280x720 (HD)", 1280, 720, false },
    { "1366x768", 1366, 768, false },
    { "2560x1440 (QHD)", 2560, 1440, false },
    { "3840x2160 (4K)", 3840, 2160, false },
    { "800x600", 800, 600, false },
    { "1024x768", 1024, 768, false },
    { "640x480", 640, 480, false },
};

/* 해상도 프리셋 (세로모드 - 모바일) */
static const ResolutionPreset g_portraitResolutions[] = {
    { "1080x1920 (FHD)", 1080, 1920, true },
    { "720x1280 (HD)", 720, 1280, true },
    { "1440x2560 (QHD)", 1440, 2560, true },
    { "1125x2436 (iPhone X)", 1125, 2436, true },
    { "1170x2532 (iPhone 12)", 1170, 2532, true },
    { "1080x2340 (Android)", 1080, 2340, true },
    { "768x1024 (iPad)", 768, 1024, true },
    { "480x800", 480, 800, true },
};

/* 비율 프리셋 */
static const AspectRatioPreset g_aspectRatios[] = {
    { "16:9", 16.0f / 9.0f },
    { "16:10", 16.0f / 10.0f },
    { "4:3", 4.0f / 3.0f },
    { "21:9 (Ultrawide)", 21.0f / 9.0f },
    { "9:16 (Portrait)", 9.0f / 16.0f },
    { "3:4 (Portrait)", 3.0f / 4.0f },
    { "9:19.5 (iPhone)", 9.0f / 19.5f },
    { "1:1 (Square)", 1.0f },
};

static const int g_numLandscapeResolutions = sizeof(g_landscapeResolutions) / sizeof(g_landscapeResolutions[0]);
static const int g_numPortraitResolutions = sizeof(g_portraitResolutions) / sizeof(g_portraitResolutions[0]);
static const int g_numAspectRatios = sizeof(g_aspectRatios) / sizeof(g_aspectRatios[0]);

/* Main Process 모드에서 직접 실행 */
class InProcessRunner {
public:
    InProcessRunner() : m_ctx(nullptr), m_running(false), m_lastTime(0) {}
    ~InProcessRunner() { stop(); }

    bool start(int width, int height) {
        if (m_running) return true;

        m_ctx = engine_create(width, height);
        if (!m_ctx) {
            fprintf(stderr, "[Editor] Engine creation failed\n");
            return false;
        }

        usercode_init(m_ctx);
        m_running = true;
        m_lastTime = engine_get_time(m_ctx);

        printf("[Editor] In-process runner started (%dx%d)\n", width, height);
        return true;
    }

    void stop() {
        if (!m_running) return;

        usercode_shutdown(m_ctx);
        engine_destroy(m_ctx);
        m_ctx = nullptr;
        m_running = false;

        printf("[Editor] In-process runner stopped\n");
    }

    bool resize(int width, int height) {
        if (!m_running || !m_ctx) return false;
        if (width <= 0 || height <= 0) return false;
        if (width == engine_get_width(m_ctx) && height == engine_get_height(m_ctx)) return true;

        bool result = engine_resize(m_ctx, width, height);
        if (result) {
            printf("[Editor] In-process runner resized to %dx%d\n", width, height);
        }
        return result;
    }

    void update() {
        if (!m_running || !m_ctx) return;

        engine_begin_frame(m_ctx);

        float currentTime = engine_get_time(m_ctx);
        float deltaTime = currentTime - m_lastTime;
        m_lastTime = currentTime;

        usercode_update(m_ctx, deltaTime);
        usercode_render(m_ctx);

        engine_end_frame(m_ctx);
    }

    bool isRunning() const { return m_running; }
    uint8_t* getPixels() const { return m_ctx ? engine_get_pixels(m_ctx) : nullptr; }
    int getWidth() const { return m_ctx ? engine_get_width(m_ctx) : 0; }
    int getHeight() const { return m_ctx ? engine_get_height(m_ctx) : 0; }
    uint32_t getFrameNumber() const { return m_ctx ? engine_get_frame_number(m_ctx) : 0; }

    void setMousePosition(int x, int y) {
        if (m_ctx) engine_set_mouse_position(m_ctx, x, y);
    }
    void setMouseButton(int button, bool pressed) {
        if (m_ctx) engine_set_mouse_button(m_ctx, button, pressed);
    }

private:
    EngineContext* m_ctx;
    bool m_running;
    float m_lastTime;
};

int run_editor() {
    printf("[Editor] Starting...\n");

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "[Editor] SDL init failed: %s\n", SDL_GetError());
        return -1;
    }

    /* OpenGL 속성 설정 */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 6);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow(
        "Editor",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1280, 720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
    );
    if (!window) {
        fprintf(stderr, "[Editor] Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        return -1;
    }

    SDL_GLContext glContext = SDL_GL_CreateContext(window);
    if (!glContext) {
        fprintf(stderr, "[Editor] OpenGL context creation failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    SDL_GL_MakeCurrent(window, glContext);
    SDL_GL_SetSwapInterval(1);  /* VSync */

    if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress)) {
        fprintf(stderr, "[Editor] OpenGL load failed\n");
        SDL_GL_DeleteContext(glContext);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    printf("[Editor] OpenGL %s\n", glGetString(GL_VERSION));

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();

    ImGui_ImplSDL2_InitForOpenGL(window, glContext);
    ImGui_ImplOpenGL3_Init("#version 460");

    /* 공유 메모리 (Child Process 모드용) */
    SharedMemory shm;
    bool shmCreated = shm_create_host(&shm);

    /* 텍스처 */
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SHM_MAX_WIDTH, SHM_MAX_HEIGHT,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    /* 실행 관리자들 */
    WorkerProcessManager childProcess;
    InProcessRunner inProcessRunner;

    /* 설정 */
    bool autoRestart = true;
    bool useChildProcess = true;  /* Child Process 사용 여부 */

    /* 해상도/비율 설정 */
    AspectMode aspectMode = AspectMode::Free;
    int selectedLandscapeRes = 7;  /* 640x480 기본값 */
    int selectedPortraitRes = 0;
    int selectedAspectRatio = 0;   /* 16:9 기본값 */
    bool usePortraitMode = false;
    int targetWidth = 640;
    int targetHeight = 480;
    float targetAspectRatio = 16.0f / 9.0f;

    /* 상태 */
    bool isPlaying = false;
    bool workerConnected = false;
    bool crashed = false;
    uint32_t crashCount = 0;
    uint32_t currentWidth = 640, currentHeight = 480, frameNumber = 0;

    /* Game View 영역 크기 (동적 해상도 계산용) */
    float gameViewWidth = 640.0f;
    float gameViewHeight = 480.0f;

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT) {
                running = false;
            }
            if (event.type == SDL_WINDOWEVENT &&
                event.window.event == SDL_WINDOWEVENT_CLOSE &&
                event.window.windowID == SDL_GetWindowID(window)) {
                running = false;
            }
        }

        /* 프레임 업데이트 */
        if (isPlaying) {
            if (useChildProcess) {
                /* Child Process 모드 */
                if (shm_wait_frame_ready(&shm, 0)) {
                    if (shm_lock(&shm, 16)) {
                        IpcOutputState output;
                        if (ipc_read_output(&shm, &output) && output.pixels) {
                            currentWidth = output.width;
                            currentHeight = output.height;
                            frameNumber = output.frame_number;

                            glBindTexture(GL_TEXTURE_2D, texture);
                            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                            currentWidth, currentHeight,
                                            GL_RGBA, GL_UNSIGNED_BYTE, output.pixels);

                            workerConnected = true;
                        }
                        shm_unlock(&shm);
                        shm_signal_frame_consumed(&shm);
                    }
                }

                /* 크래시 감지 */
                if (!childProcess.isRunning() && workerConnected) {
                    workerConnected = false;
                    crashed = true;
                    crashCount++;
                    isPlaying = false;
                }
            } else {
                /* Main Process 모드 */
                inProcessRunner.update();

                currentWidth = inProcessRunner.getWidth();
                currentHeight = inProcessRunner.getHeight();
                frameNumber = inProcessRunner.getFrameNumber();

                uint8_t* pixels = inProcessRunner.getPixels();
                if (pixels && currentWidth > 0 && currentHeight > 0) {
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                    currentWidth, currentHeight,
                                    GL_RGBA, GL_UNSIGNED_BYTE, pixels);
                    workerConnected = true;
                }
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        /* 메뉴바 */
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("Exit")) {
                    running = false;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Play")) {
                if (ImGui::MenuItem("Start", nullptr, false, !isPlaying)) {
                    crashed = false;
                    /* 시작 해상도 계산 */
                    int startWidth = targetWidth;
                    int startHeight = targetHeight;
                    if (aspectMode == AspectMode::Free) {
                        startWidth = (int)gameViewWidth;
                        startHeight = (int)gameViewHeight;
                    } else if (aspectMode == AspectMode::FixedRatio) {
                        if (gameViewWidth / gameViewHeight > targetAspectRatio) {
                            startHeight = (int)gameViewHeight;
                            startWidth = (int)(gameViewHeight * targetAspectRatio);
                        } else {
                            startWidth = (int)gameViewWidth;
                            startHeight = (int)(gameViewWidth / targetAspectRatio);
                        }
                    }
                    startWidth = startWidth < 64 ? 64 : (startWidth > SHM_MAX_WIDTH ? SHM_MAX_WIDTH : startWidth);
                    startHeight = startHeight < 64 ? 64 : (startHeight > SHM_MAX_HEIGHT ? SHM_MAX_HEIGHT : startHeight);

                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->header.should_exit = false;
                            shm.data->header.frame_width = startWidth;
                            shm.data->header.frame_height = startHeight;
                            shm_unlock(&shm);
                        }
                        childProcess.start();
                    } else {
                        inProcessRunner.start(startWidth, startHeight);
                    }
                    isPlaying = true;
                }
                if (ImGui::MenuItem("Stop", nullptr, false, isPlaying)) {
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->header.should_exit = true;
                            shm_unlock(&shm);
                        }
                        Sleep(500);
                        childProcess.terminate();
                    } else {
                        inProcessRunner.stop();
                    }
                    workerConnected = false;
                    isPlaying = false;
                }
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        /* Control Panel */
        ImGui::Begin("Control");
        {
            const char* status = "Stopped";
            ImVec4 color = ImVec4(0.5f, 0.5f, 0.5f, 1);

            if (isPlaying) {
                if (workerConnected) {
                    status = "Playing";
                    color = ImVec4(0, 1, 0, 1);
                } else {
                    status = "Starting...";
                    color = ImVec4(1, 1, 0, 1);
                }
            } else if (crashed) {
                status = "Crashed";
                color = ImVec4(1, 0, 0, 1);
            }

            ImGui::TextColored(color, "Status: %s", status);

            if (useChildProcess && childProcess.isRunning()) {
                ImGui::Text("PID: %u", childProcess.getPid());
            }

            ImGui::Text("Frame: %u", frameNumber);

            if (useChildProcess) {
                ImGui::Text("Crashes: %u", crashCount);
            }

            ImGui::Separator();

            /* Play/Stop 버튼 */
            if (!isPlaying) {
                if (ImGui::Button("Play", ImVec2(-1, 30))) {
                    crashed = false;
                    /* 시작 해상도 계산 */
                    int startWidth = targetWidth;
                    int startHeight = targetHeight;
                    if (aspectMode == AspectMode::Free) {
                        startWidth = (int)gameViewWidth;
                        startHeight = (int)gameViewHeight;
                    } else if (aspectMode == AspectMode::FixedRatio) {
                        if (gameViewWidth / gameViewHeight > targetAspectRatio) {
                            startHeight = (int)gameViewHeight;
                            startWidth = (int)(gameViewHeight * targetAspectRatio);
                        } else {
                            startWidth = (int)gameViewWidth;
                            startHeight = (int)(gameViewWidth / targetAspectRatio);
                        }
                    }
                    startWidth = startWidth < 64 ? 64 : (startWidth > SHM_MAX_WIDTH ? SHM_MAX_WIDTH : startWidth);
                    startHeight = startHeight < 64 ? 64 : (startHeight > SHM_MAX_HEIGHT ? SHM_MAX_HEIGHT : startHeight);

                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->header.should_exit = false;
                            shm.data->header.frame_width = startWidth;
                            shm.data->header.frame_height = startHeight;
                            shm_unlock(&shm);
                        }
                        childProcess.start();
                    } else {
                        inProcessRunner.start(startWidth, startHeight);
                    }
                    isPlaying = true;
                }
            } else {
                if (ImGui::Button("Stop", ImVec2(-1, 30))) {
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->header.should_exit = true;
                            shm_unlock(&shm);
                        }
                        Sleep(500);
                        childProcess.terminate();
                    } else {
                        inProcessRunner.stop();
                    }
                    workerConnected = false;
                    isPlaying = false;
                }
            }

            ImGui::Separator();
            ImGui::Text("Options:");

            /* 실행 모드 선택 (플레이 중에는 변경 불가) */
            ImGui::BeginDisabled(isPlaying);
            ImGui::Checkbox("Use Child Process", &useChildProcess);
            ImGui::EndDisabled();

            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip(useChildProcess ?
                    "Crash-isolated: UserCode runs in separate process" :
                    "Direct: UserCode runs in main process (faster, but crashes affect editor)");
            }

            /* Auto Restart (Child Process 모드에서만) */
            if (useChildProcess) {
                ImGui::Checkbox("Auto Restart on Crash", &autoRestart);

                if (autoRestart && crashed && !isPlaying) {
                    crashed = false;
                    /* 시작 해상도 계산 */
                    int startWidth = targetWidth;
                    int startHeight = targetHeight;
                    if (aspectMode == AspectMode::Free) {
                        startWidth = (int)gameViewWidth;
                        startHeight = (int)gameViewHeight;
                    } else if (aspectMode == AspectMode::FixedRatio) {
                        if (gameViewWidth / gameViewHeight > targetAspectRatio) {
                            startHeight = (int)gameViewHeight;
                            startWidth = (int)(gameViewHeight * targetAspectRatio);
                        } else {
                            startWidth = (int)gameViewWidth;
                            startHeight = (int)(gameViewWidth / targetAspectRatio);
                        }
                    }
                    startWidth = startWidth < 64 ? 64 : (startWidth > SHM_MAX_WIDTH ? SHM_MAX_WIDTH : startWidth);
                    startHeight = startHeight < 64 ? 64 : (startHeight > SHM_MAX_HEIGHT ? SHM_MAX_HEIGHT : startHeight);

                    if (shm_lock(&shm, 100)) {
                        shm.data->header.should_exit = false;
                        shm.data->header.frame_width = startWidth;
                        shm.data->header.frame_height = startHeight;
                        shm_unlock(&shm);
                    }
                    childProcess.start();
                    isPlaying = true;
                }
            }

            /* 해상도/비율 설정 */
            ImGui::Separator();
            ImGui::Text("Resolution:");

            /* Aspect Mode 선택 */
            const char* aspectModeNames[] = { "Free Aspect", "Fixed Ratio", "Fixed Resolution" };
            int currentAspectMode = static_cast<int>(aspectMode);
            if (ImGui::Combo("Mode", &currentAspectMode, aspectModeNames, 3)) {
                aspectMode = static_cast<AspectMode>(currentAspectMode);
            }

            if (aspectMode == AspectMode::FixedRatio) {
                /* 비율 선택 */
                if (ImGui::BeginCombo("Ratio", g_aspectRatios[selectedAspectRatio].name)) {
                    for (int i = 0; i < g_numAspectRatios; i++) {
                        bool isSelected = (selectedAspectRatio == i);
                        if (ImGui::Selectable(g_aspectRatios[i].name, isSelected)) {
                            selectedAspectRatio = i;
                            targetAspectRatio = g_aspectRatios[i].ratio;
                        }
                        if (isSelected) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
            }
            else if (aspectMode == AspectMode::FixedResolution) {
                /* 가로/세로 모드 선택 */
                ImGui::Checkbox("Portrait Mode", &usePortraitMode);

                if (!usePortraitMode) {
                    /* 가로모드 해상도 */
                    if (ImGui::BeginCombo("Resolution", g_landscapeResolutions[selectedLandscapeRes].name)) {
                        for (int i = 0; i < g_numLandscapeResolutions; i++) {
                            bool isSelected = (selectedLandscapeRes == i);
                            if (ImGui::Selectable(g_landscapeResolutions[i].name, isSelected)) {
                                selectedLandscapeRes = i;
                                targetWidth = g_landscapeResolutions[i].width;
                                targetHeight = g_landscapeResolutions[i].height;
                            }
                            if (isSelected) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                } else {
                    /* 세로모드 해상도 */
                    if (ImGui::BeginCombo("Resolution", g_portraitResolutions[selectedPortraitRes].name)) {
                        for (int i = 0; i < g_numPortraitResolutions; i++) {
                            bool isSelected = (selectedPortraitRes == i);
                            if (ImGui::Selectable(g_portraitResolutions[i].name, isSelected)) {
                                selectedPortraitRes = i;
                                targetWidth = g_portraitResolutions[i].width;
                                targetHeight = g_portraitResolutions[i].height;
                            }
                            if (isSelected) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                }
            }

            /* 현재/목표 해상도 표시 */
            if (isPlaying) {
                ImGui::Text("Rendering: %dx%d", currentWidth, currentHeight);
            }
        }
        ImGui::End();

        /* Viewport */
        ImGui::Begin("Game View");
        {
            ImVec2 avail = ImGui::GetContentRegionAvail();
            gameViewWidth = avail.x > 0 ? avail.x : 640.0f;
            gameViewHeight = avail.y > 0 ? avail.y : 480.0f;

            /* 동적 해상도 계산 (Free Aspect, Fixed Ratio) */
            int dynamicWidth = targetWidth;
            int dynamicHeight = targetHeight;

            switch (aspectMode) {
                case AspectMode::Free:
                    /* 창 영역에 꽉 차게 */
                    dynamicWidth = (int)gameViewWidth;
                    dynamicHeight = (int)gameViewHeight;
                    break;
                case AspectMode::FixedRatio:
                    /* 선택한 비율에 맞게 창 영역 내 최대 크기 계산 */
                    if (gameViewWidth / gameViewHeight > targetAspectRatio) {
                        dynamicHeight = (int)gameViewHeight;
                        dynamicWidth = (int)(gameViewHeight * targetAspectRatio);
                    } else {
                        dynamicWidth = (int)gameViewWidth;
                        dynamicHeight = (int)(gameViewWidth / targetAspectRatio);
                    }
                    break;
                case AspectMode::FixedResolution:
                    /* 고정 해상도 사용 */
                    dynamicWidth = targetWidth;
                    dynamicHeight = targetHeight;
                    break;
            }

            /* 최소/최대 크기 제한 */
            dynamicWidth = dynamicWidth < 64 ? 64 : (dynamicWidth > SHM_MAX_WIDTH ? SHM_MAX_WIDTH : dynamicWidth);
            dynamicHeight = dynamicHeight < 64 ? 64 : (dynamicHeight > SHM_MAX_HEIGHT ? SHM_MAX_HEIGHT : dynamicHeight);

            /* 플레이 중일 때 해상도 변경 적용 */
            if (isPlaying) {
                if (dynamicWidth != (int)currentWidth || dynamicHeight != (int)currentHeight) {
                    if (useChildProcess) {
                        /* Child Process 모드: IPC로 새 해상도 전달 */
                        if (shm_lock(&shm, 1)) {
                            shm.data->header.frame_width = dynamicWidth;
                            shm.data->header.frame_height = dynamicHeight;
                            shm_unlock(&shm);
                        }
                    } else {
                        /* In-Process 모드: 직접 resize */
                        inProcessRunner.resize(dynamicWidth, dynamicHeight);
                    }
                }
            }

            if (workerConnected && currentWidth > 0 && currentHeight > 0) {
                /* Free Aspect: 창 영역 전체 사용, 그 외: 비율 유지 */
                float w, h, ox, oy;
                if (aspectMode == AspectMode::Free) {
                    w = avail.x;
                    h = avail.y;
                    ox = 0;
                    oy = 0;
                } else {
                    float displayAspect = (float)currentWidth / currentHeight;
                    w = avail.x;
                    h = avail.x / displayAspect;
                    if (h > avail.y) { h = avail.y; w = avail.y * displayAspect; }
                    ox = (avail.x - w) * 0.5f;
                    oy = (avail.y - h) * 0.5f;
                }

                ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + ox,
                                           ImGui::GetCursorPosY() + oy));

                ImVec2 imagePos = ImGui::GetCursorScreenPos();
                ImVec2 uv0(0, 0);
                ImVec2 uv1((float)currentWidth / SHM_MAX_WIDTH, (float)currentHeight / SHM_MAX_HEIGHT);
                ImGui::Image((ImTextureID)(intptr_t)texture, ImVec2(w, h), uv0, uv1);

                /* Game View 내 마우스 입력 처리 */
                if (ImGui::IsItemHovered()) {
                    ImVec2 mousePos = ImGui::GetMousePos();
                    int mx = (int)((mousePos.x - imagePos.x) / w * currentWidth);
                    int my = (int)((mousePos.y - imagePos.y) / h * currentHeight);
                    bool leftBtn = ImGui::IsMouseDown(ImGuiMouseButton_Left);
                    bool rightBtn = ImGui::IsMouseDown(ImGuiMouseButton_Right);
                    bool middleBtn = ImGui::IsMouseDown(ImGuiMouseButton_Middle);

                    if (useChildProcess) {
                        /* Child Process 모드: IPC로 전달 */
                        if (shm_lock(&shm, 1)) {
                            IpcInputState input = {};
                            input.mouse_x = mx;
                            input.mouse_y = my;
                            input.mouse_buttons[0] = leftBtn;
                            input.mouse_buttons[1] = rightBtn;
                            input.mouse_buttons[2] = middleBtn;
                            ipc_write_input(&shm, &input);
                            shm_unlock(&shm);
                        }
                    } else {
                        /* In-Process 모드: 직접 전달 */
                        inProcessRunner.setMousePosition(mx, my);
                        inProcessRunner.setMouseButton(ENGINE_MOUSE_LEFT, leftBtn);
                        inProcessRunner.setMouseButton(ENGINE_MOUSE_RIGHT, rightBtn);
                        inProcessRunner.setMouseButton(ENGINE_MOUSE_MIDDLE, middleBtn);
                    }
                }
            } else {
                /* 플레이 전 미리보기 */
                float pw, ph, pox, poy;

                if (aspectMode == AspectMode::Free) {
                    /* Free Aspect: 전체 영역 사용 */
                    pw = avail.x;
                    ph = avail.y;
                    pox = 0;
                    poy = 0;
                } else {
                    /* Fixed Ratio / Fixed Resolution: 비율에 맞게 표시 */
                    float previewAspect;
                    if (aspectMode == AspectMode::FixedRatio) {
                        previewAspect = targetAspectRatio;
                    } else {
                        previewAspect = (float)targetWidth / targetHeight;
                    }

                    pw = avail.x;
                    ph = avail.x / previewAspect;
                    if (ph > avail.y) { ph = avail.y; pw = avail.y * previewAspect; }
                    pox = (avail.x - pw) * 0.5f;
                    poy = (avail.y - ph) * 0.5f;
                }

                /* 미리보기 영역 테두리 표시 */
                ImVec2 cursorPos = ImGui::GetCursorScreenPos();
                ImVec2 rectMin(cursorPos.x + pox, cursorPos.y + poy);
                ImVec2 rectMax(rectMin.x + pw, rectMin.y + ph);
                ImGui::GetWindowDrawList()->AddRect(rectMin, rectMax,
                    IM_COL32(100, 100, 100, 255), 0.0f, 0, 2.0f);

                /* 중앙 텍스트 */
                const char* previewText = "Press Play to start";
                ImVec2 ts = ImGui::CalcTextSize(previewText);
                float textX = pox + (pw - ts.x) * 0.5f;
                float textY = poy + (ph - ts.y) * 0.5f;
                ImGui::SetCursorPos(ImVec2(textX + ImGui::GetWindowContentRegionMin().x,
                                           textY + ImGui::GetWindowContentRegionMin().y));
                ImGui::TextDisabled("%s", previewText);

                /* 해상도 정보 표시 */
                char resInfo[64];
                if (aspectMode == AspectMode::FixedResolution) {
                    snprintf(resInfo, sizeof(resInfo), "%dx%d", targetWidth, targetHeight);
                } else if (aspectMode == AspectMode::FixedRatio) {
                    snprintf(resInfo, sizeof(resInfo), "%s (%dx%d)",
                             g_aspectRatios[selectedAspectRatio].name,
                             dynamicWidth, dynamicHeight);
                } else {
                    snprintf(resInfo, sizeof(resInfo), "Free (%dx%d)", dynamicWidth, dynamicHeight);
                }
                ImVec2 resTs = ImGui::CalcTextSize(resInfo);
                float resX = pox + (pw - resTs.x) * 0.5f;
                float resY = poy + ph - resTs.y - 10;
                ImGui::SetCursorPos(ImVec2(resX + ImGui::GetWindowContentRegionMin().x,
                                           resY + ImGui::GetWindowContentRegionMin().y));
                ImGui::TextDisabled("%s", resInfo);
            }
        }
        ImGui::End();

        ImGui::Render();
        int dw, dh;
        SDL_GL_GetDrawableSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        SDL_GL_SwapWindow(window);
    }

    /* 종료 처리 */
    if (useChildProcess) {
        if (shm_lock(&shm, 100)) {
            shm.data->header.should_exit = true;
            shm_unlock(&shm);
        }
        Sleep(200);
        childProcess.terminate();
    } else {
        inProcessRunner.stop();
    }

    glDeleteTextures(1, &texture);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DeleteContext(glContext);
    SDL_DestroyWindow(window);
    SDL_Quit();

    if (shmCreated) {
        shm_disconnect(&shm);
    }

    return 0;
}
