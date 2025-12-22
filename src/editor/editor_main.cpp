#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "../shared/shared_memory.h"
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

    int width = shm.data->width > 0 ? shm.data->width : 640;
    int height = shm.data->height > 0 ? shm.data->height : 480;

    EngineContext* ctx = engine_create(width, height);
    if (!ctx) {
        fprintf(stderr, "[Worker] Engine creation failed\n");
        shm_disconnect(&shm);
        return -1;
    }

    usercode_init(ctx);

    if (shm_lock(&shm, 1000)) {
        shm.data->status = RENDERER_RUNNING;
        shm_unlock(&shm);
    }

    printf("[Worker] Running (%dx%d)\n", width, height);

    float last_time = engine_get_time(ctx);
    bool running = true;

    while (running) {
        if (shm_lock(&shm, 1)) {
            if (shm.data->should_exit) {
                running = false;
                shm.data->status = RENDERER_SHUTDOWN;
            }
            /* 마우스 입력 읽기 */
            engine_set_mouse_position(ctx, shm.data->mouse_x, shm.data->mouse_y);
            engine_set_mouse_button(ctx, ENGINE_MOUSE_LEFT, shm.data->mouse_buttons[0]);
            engine_set_mouse_button(ctx, ENGINE_MOUSE_RIGHT, shm.data->mouse_buttons[1]);
            engine_set_mouse_button(ctx, ENGINE_MOUSE_MIDDLE, shm.data->mouse_buttons[2]);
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

        if (shm_lock(&shm, 16)) {
            shm.data->width = engine_get_width(ctx);
            shm.data->height = engine_get_height(ctx);
            shm.data->frame_number = engine_get_frame_number(ctx);
            memcpy(shm.data->pixels, engine_get_pixels(ctx), width * height * 4);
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
 * Editor UI (GLFW + ImGui)
 * ============================================================ */
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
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

    if (!glfwInit()) {
        fprintf(stderr, "[Editor] GLFW init failed\n");
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "Editor", nullptr, nullptr);
    if (!window) {
        fprintf(stderr, "[Editor] Window creation failed\n");
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) {
        fprintf(stderr, "[Editor] OpenGL load failed\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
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

    /* 상태 */
    bool isPlaying = false;
    bool workerConnected = false;
    bool crashed = false;
    uint32_t crashCount = 0;
    uint32_t currentWidth = 640, currentHeight = 480, frameNumber = 0;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        /* 프레임 업데이트 */
        if (isPlaying) {
            if (useChildProcess) {
                /* Child Process 모드 */
                if (shm_wait_frame_ready(&shm, 0)) {
                    if (shm_lock(&shm, 16)) {
                        if (shm.data->status == RENDERER_RUNNING) {
                            currentWidth = shm.data->width;
                            currentHeight = shm.data->height;
                            frameNumber = shm.data->frame_number;

                            glBindTexture(GL_TEXTURE_2D, texture);
                            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                            currentWidth, currentHeight,
                                            GL_RGBA, GL_UNSIGNED_BYTE, shm.data->pixels);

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
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        /* 메뉴바 */
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("Exit"))
                    glfwSetWindowShouldClose(window, true);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Play")) {
                if (ImGui::MenuItem("Start", nullptr, false, !isPlaying)) {
                    crashed = false;
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->should_exit = false;
                            shm.data->status = RENDERER_INITIALIZING;
                            shm_unlock(&shm);
                        }
                        childProcess.start();
                    } else {
                        inProcessRunner.start(640, 480);
                    }
                    isPlaying = true;
                }
                if (ImGui::MenuItem("Stop", nullptr, false, isPlaying)) {
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->should_exit = true;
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
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->should_exit = false;
                            shm.data->status = RENDERER_INITIALIZING;
                            shm_unlock(&shm);
                        }
                        childProcess.start();
                    } else {
                        inProcessRunner.start(640, 480);
                    }
                    isPlaying = true;
                }
            } else {
                if (ImGui::Button("Stop", ImVec2(-1, 30))) {
                    if (useChildProcess) {
                        if (shm_lock(&shm, 100)) {
                            shm.data->should_exit = true;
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
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = false;
                        shm.data->status = RENDERER_INITIALIZING;
                        shm_unlock(&shm);
                    }
                    childProcess.start();
                    isPlaying = true;
                }
            }
        }
        ImGui::End();

        /* Viewport */
        ImGui::Begin("Game View");
        {
            if (workerConnected && currentWidth > 0 && currentHeight > 0) {
                ImVec2 avail = ImGui::GetContentRegionAvail();
                float aspect = (float)currentWidth / currentHeight;
                float w = avail.x;
                float h = avail.x / aspect;
                if (h > avail.y) { h = avail.y; w = avail.y * aspect; }

                float ox = (avail.x - w) * 0.5f;
                float oy = (avail.y - h) * 0.5f;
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
                        /* Child Process 모드: 공유 메모리로 전달 */
                        if (shm_lock(&shm, 1)) {
                            shm.data->mouse_x = mx;
                            shm.data->mouse_y = my;
                            shm.data->mouse_buttons[0] = leftBtn;
                            shm.data->mouse_buttons[1] = rightBtn;
                            shm.data->mouse_buttons[2] = middleBtn;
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
                ImVec2 avail = ImGui::GetContentRegionAvail();
                ImVec2 ts = ImGui::CalcTextSize("Press Play to start");
                ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f + ImGui::GetCursorPosX(),
                                           (avail.y - ts.y) * 0.5f + ImGui::GetCursorPosY()));
                ImGui::TextDisabled("Press Play to start");
            }
        }
        ImGui::End();

        ImGui::Render();
        int dw, dh;
        glfwGetFramebufferSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    /* 종료 처리 */
    if (useChildProcess) {
        if (shm_lock(&shm, 100)) {
            shm.data->should_exit = true;
            shm_unlock(&shm);
        }
        Sleep(200);
        childProcess.terminate();
    } else {
        inProcessRunner.stop();
    }

    glDeleteTextures(1, &texture);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();

    if (shmCreated) {
        shm_disconnect(&shm);
    }

    return 0;
}
