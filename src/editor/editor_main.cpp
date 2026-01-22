#include <cstdio>
#include <cmath>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "../engine/engine.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include "engine/bgfx-imgui/imgui_impl_bgfx.h"

/* ============================================================
 * Main
 * ============================================================ */
int main(int argc, char* argv[]) {
    (void)argc; (void)argv;

    printf("[Editor] Starting...\n");

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "[Editor] SDL init failed: %s\n", SDL_GetError());
        return -1;
    }

    int windowWidth = 1280;
    int windowHeight = 720;

    SDL_Window* window = SDL_CreateWindow(
        "Editor",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        windowWidth, windowHeight,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
    );
    if (!window) {
        fprintf(stderr, "[Editor] Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        return -1;
    }

    /* bgfx 초기화 (EngineLib을 통해) */
    SDL_SysWMinfo wmi;
    SDL_VERSION(&wmi.version);
    if (!SDL_GetWindowWMInfo(window, &wmi)) {
        fprintf(stderr, "[Editor] SDL_GetWindowWMInfo failed\n");
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

#ifdef _WIN32
    void* nwh = wmi.info.win.window;
#else
    void* nwh = nullptr;
#endif

    if (!engine_bgfx_init(nwh, windowWidth, windowHeight)) {
        fprintf(stderr, "[Editor] bgfx init failed\n");
        SDL_DestroyWindow(window);
        SDL_Quit();
        return -1;
    }

    printf("[Editor] bgfx initialized (renderer: %s)\n",
           engine_bgfx_get_renderer_name());

    /* ImGui 초기화 */
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    /* EngineLib에 ImGui 컨텍스트 공유 */
    engine_imgui_set_context(ImGui::GetCurrentContext());

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();

    ImGui_ImplSDL2_InitForOther(window);
    ImGui_Implbgfx_Init(255);  /* View 255 for ImGui */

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

        /* 윈도우 리사이즈 처리 */
        int newWidth, newHeight;
        SDL_GetWindowSize(window, &newWidth, &newHeight);
        if (newWidth != windowWidth || newHeight != windowHeight) {
            windowWidth = newWidth;
            windowHeight = newHeight;
            engine_bgfx_reset(windowWidth, windowHeight);
        }

        /* ImGui 프레임 시작 */
        ImGui_Implbgfx_NewFrame();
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
            ImGui::EndMainMenuBar();
        }

        /* Demo Window */
        ImGui::ShowDemoWindow();

        ImGui::Render();

        /* bgfx 클리어 및 렌더링 */
        engine_bgfx_set_view_clear(255, 0x303030ff, 1.0f);
        engine_bgfx_set_view_rect(255, 0, 0, windowWidth, windowHeight);
        engine_bgfx_touch(255);

        ImGui_Implbgfx_RenderDrawLists(ImGui::GetDrawData());

        engine_bgfx_frame();
    }

    /* 종료 처리 */
    ImGui_Implbgfx_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();

    engine_bgfx_shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
