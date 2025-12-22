#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "shared_memory.h"

/* ============================================================
 * Forward declarations
 * ============================================================ */
int run_host(int argc, char* argv[]);
int run_renderer();

/* ============================================================
 * Entry Point
 * ============================================================ */
int main(int argc, char* argv[]) {
    /* 인자 확인: --renderer면 렌더러 모드 */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--renderer") == 0) {
            return run_renderer();
        }
    }

    /* 기본: Host 모드 */
    return run_host(argc, argv);
}

/* ============================================================
 * Renderer Process (SDL)
 * ============================================================ */
#include <SDL.h>

int run_renderer() {
    printf("[Renderer] Starting...\n");

    SharedMemory shm;
    if (!shm_connect_client(&shm)) {
        return -1;
    }

    /* SDL 초기화 */
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "[Renderer] SDL init failed: %s\n", SDL_GetError());
        shm_disconnect(&shm);
        return -1;
    }

    int width = shm.data->width > 0 ? shm.data->width : 640;
    int height = shm.data->height > 0 ? shm.data->height : 480;

    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(
        0, width, height, 32, SDL_PIXELFORMAT_RGBA32
    );

    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    if (!surface || !renderer) {
        fprintf(stderr, "[Renderer] Failed to create surface/renderer\n");
        SDL_Quit();
        shm_disconnect(&shm);
        return -1;
    }

    if (shm_lock(&shm, 1000)) {
        shm.data->status = RENDERER_RUNNING;
        shm_unlock(&shm);
    }

    printf("[Renderer] Running (%dx%d)\n", width, height);

    uint32_t frame = 0;
    bool running = true;

    while (running) {
        /* 호스트 명령 확인 */
        if (shm_lock(&shm, 1)) {
            if (shm.data->should_exit) {
                running = false;
                shm.data->status = RENDERER_SHUTDOWN;
            }
            shm_unlock(&shm);

            if (!running) break;
        }

        /* 이전 프레임 소비 대기 */
        shm_wait_frame_consumed(&shm, 16);

        /* 렌더링 */
        frame++;
        float t = frame * 0.016f;

        /* 배경 */
        SDL_SetRenderDrawColor(renderer, 20, 25, 35, 255);
        SDL_RenderClear(renderer);

        /* 그리드 */
        SDL_SetRenderDrawColor(renderer, 40, 45, 55, 255);
        for (int x = 0; x < width; x += 32)
            SDL_RenderDrawLine(renderer, x, 0, x, height);
        for (int y = 0; y < height; y += 32)
            SDL_RenderDrawLine(renderer, 0, y, width, y);

        /* 회전하는 사각형들 */
        int cx = width / 2;
        int cy = height / 2;

        for (int i = 0; i < 8; i++) {
            float angle = t + i * (3.14159f / 4);
            float radius = 80.0f + sinf(t * 2 + i) * 30.0f;

            int x = cx + (int)(cosf(angle) * radius) - 20;
            int y = cy + (int)(sinf(angle) * radius) - 20;

            int r = (int)((sinf(t + i * 0.5f) + 1) * 100 + 55);
            int g = (int)((sinf(t + i * 0.5f + 2.0f) + 1) * 100 + 55);
            int b = (int)((sinf(t + i * 0.5f + 4.0f) + 1) * 100 + 55);

            SDL_Rect rect = { x, y, 40, 40 };
            SDL_SetRenderDrawColor(renderer, r, g, b, 255);
            SDL_RenderFillRect(renderer, &rect);
        }

        /* 중앙 원 */
        SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);
        int px = cx + 50, py = cy;
        for (int i = 1; i <= 32; i++) {
            float a = (i / 32.0f) * 2 * 3.14159f;
            int nx = cx + (int)(cosf(a) * 50);
            int ny = cy + (int)(sinf(a) * 50);
            SDL_RenderDrawLine(renderer, px, py, nx, ny);
            px = nx; py = ny;
        }

        /* 테두리 */
        SDL_SetRenderDrawColor(renderer, 80, 120, 200, 255);
        SDL_Rect border = { 2, 2, width - 4, height - 4 };
        SDL_RenderDrawRect(renderer, &border);

        /* 공유 메모리에 복사 */
        if (shm_lock(&shm, 16)) {
            shm.data->width = width;
            shm.data->height = height;
            shm.data->frame_number = frame;
            memcpy(shm.data->pixels, surface->pixels, width * height * 4);
            shm_unlock(&shm);
        }

        shm_signal_frame_ready(&shm);
        SDL_Delay(16);
    }

    printf("[Renderer] Shutting down\n");

    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
    SDL_Quit();
    shm_disconnect(&shm);

    return 0;
}

/* ============================================================
 * Host Process (GLFW + ImGui)
 * ============================================================ */
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

class ChildProcessManager {
public:
    ChildProcessManager() : m_process(nullptr), m_thread(nullptr), m_pid(0) {}
    ~ChildProcessManager() { terminate(); }

    bool start() {
#ifdef _WIN32
        if (isRunning()) return true;

        /* 현재 exe 경로 얻기 */
        char path[MAX_PATH];
        GetModuleFileNameA(nullptr, path, MAX_PATH);

        std::string cmd = std::string(path) + " --renderer";

        STARTUPINFOA si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};

        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                           0, nullptr, nullptr, &si, &pi)) {
            fprintf(stderr, "[Host] CreateProcess failed: %lu\n", GetLastError());
            return false;
        }

        m_process = pi.hProcess;
        m_thread = pi.hThread;
        m_pid = pi.dwProcessId;

        printf("[Host] Renderer started (PID: %u)\n", m_pid);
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

int run_host(int argc, char* argv[]) {
    printf("[Host] Starting...\n");

    /* GLFW 초기화 */
    if (!glfwInit()) {
        fprintf(stderr, "[Host] GLFW init failed\n");
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "Engine", nullptr, nullptr);
    if (!window) {
        fprintf(stderr, "[Host] Window creation failed\n");
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) {
        fprintf(stderr, "[Host] OpenGL load failed\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    /* ImGui 초기화 */
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");

    /* 공유 메모리 생성 */
    SharedMemory shm;
    if (!shm_create_host(&shm)) {
        fprintf(stderr, "[Host] Shared memory creation failed\n");
        return -1;
    }

    /* OpenGL 텍스처 */
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SHM_MAX_WIDTH, SHM_MAX_HEIGHT,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    ChildProcessManager childProcess;

    bool autoRestart = true;
    bool rendererConnected = false;
    bool rendererCrashed = false;
    uint32_t crashCount = 0;
    uint32_t currentWidth = 0, currentHeight = 0, frameNumber = 0;

    /* 메인 루프 */
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        /* 렌더러 프레임 수신 */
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

                    rendererConnected = true;
                }
                shm_unlock(&shm);
                shm_signal_frame_consumed(&shm);
            }
        }

        /* 렌더러 상태 확인 */
        if (childProcess.isRunning()) {
            /* running */
        } else if (rendererConnected) {
            rendererConnected = false;
            rendererCrashed = true;
            crashCount++;
        }

        /* ImGui */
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
            if (ImGui::BeginMenu("Renderer")) {
                if (ImGui::MenuItem("Start", nullptr, false, !childProcess.isRunning())) {
                    rendererCrashed = false;
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = false;
                        shm.data->status = RENDERER_INITIALIZING;
                        shm_unlock(&shm);
                    }
                    childProcess.start();
                }
                if (ImGui::MenuItem("Stop", nullptr, false, childProcess.isRunning())) {
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = true;
                        shm_unlock(&shm);
                    }
                    Sleep(500);
                    childProcess.terminate();
                    rendererConnected = false;
                }
                if (ImGui::MenuItem("Restart")) {
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = true;
                        shm_unlock(&shm);
                    }
                    Sleep(100);
                    childProcess.terminate();
                    rendererConnected = false;
                    rendererCrashed = false;
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = false;
                        shm.data->status = RENDERER_INITIALIZING;
                        shm_unlock(&shm);
                    }
                    childProcess.start();
                }
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        /* 컨트롤 패널 */
        ImGui::Begin("Renderer Control");
        {
            const char* status = "Unknown";
            ImVec4 color = ImVec4(0.5f, 0.5f, 0.5f, 1);

            if (childProcess.isRunning()) {
                if (rendererConnected) {
                    status = "Running";
                    color = ImVec4(0, 1, 0, 1);
                } else {
                    status = "Starting...";
                    color = ImVec4(1, 1, 0, 1);
                }
            } else if (rendererCrashed) {
                status = "Crashed";
                color = ImVec4(1, 0, 0, 1);
            } else {
                status = "Stopped";
            }

            ImGui::TextColored(color, "Status: %s", status);
            if (childProcess.isRunning())
                ImGui::Text("PID: %u", childProcess.getPid());
            ImGui::Text("Frame: %u", frameNumber);
            ImGui::Text("Crashes: %u", crashCount);

            ImGui::Separator();

            if (!childProcess.isRunning()) {
                if (ImGui::Button("Start Renderer", ImVec2(-1, 30))) {
                    rendererCrashed = false;
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = false;
                        shm.data->status = RENDERER_INITIALIZING;
                        shm_unlock(&shm);
                    }
                    childProcess.start();
                }
            } else {
                if (ImGui::Button("Stop Renderer", ImVec2(-1, 30))) {
                    if (shm_lock(&shm, 100)) {
                        shm.data->should_exit = true;
                        shm_unlock(&shm);
                    }
                    Sleep(500);
                    childProcess.terminate();
                    rendererConnected = false;
                }
            }

            ImGui::Checkbox("Auto Restart", &autoRestart);

            if (autoRestart && rendererCrashed && !childProcess.isRunning()) {
                rendererCrashed = false;
                if (shm_lock(&shm, 100)) {
                    shm.data->should_exit = false;
                    shm.data->status = RENDERER_INITIALIZING;
                    shm_unlock(&shm);
                }
                childProcess.start();
            }
        }
        ImGui::End();

        /* 뷰포트 */
        ImGui::Begin("Scene Viewport");
        {
            if (rendererConnected && currentWidth > 0 && currentHeight > 0) {
                ImVec2 avail = ImGui::GetContentRegionAvail();
                float aspect = (float)currentWidth / currentHeight;
                float w = avail.x;
                float h = avail.x / aspect;
                if (h > avail.y) { h = avail.y; w = avail.y * aspect; }

                float ox = (avail.x - w) * 0.5f;
                float oy = (avail.y - h) * 0.5f;
                ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + ox,
                                           ImGui::GetCursorPosY() + oy));

                ImGui::Image((ImTextureID)(intptr_t)texture, ImVec2(w, h));
            } else {
                ImVec2 avail = ImGui::GetContentRegionAvail();
                ImVec2 ts = ImGui::CalcTextSize("Renderer not connected");
                ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f + ImGui::GetCursorPosX(),
                                           (avail.y - ts.y) * 0.5f + ImGui::GetCursorPosY()));
                ImGui::TextDisabled("Renderer not connected");
            }
        }
        ImGui::End();

        /* Info */
        ImGui::Begin("Info");
        ImGui::Text("Host FPS: %.1f", io.Framerate);
        ImGui::Text("Viewport: %u x %u", currentWidth, currentHeight);
        ImGui::Separator();
        ImGui::TextWrapped("Single executable with child process. "
                          "Renderer runs as '--renderer' subprocess.");
        ImGui::End();

        /* 렌더 */
        ImGui::Render();
        int dw, dh;
        glfwGetFramebufferSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    /* 종료 */
    if (shm_lock(&shm, 100)) {
        shm.data->should_exit = true;
        shm_unlock(&shm);
    }
    Sleep(200);
    childProcess.terminate();

    glDeleteTextures(1, &texture);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();
    shm_disconnect(&shm);

    return 0;
}
