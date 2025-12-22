// Derived from this Gist by Richard Gale:
//     https://gist.github.com/RichardGale/6e2b74bc42b3005e08397236e4be0fd0

// ImGui BGFX binding

// You can copy and use unmodified imgui_impl_* files in your project. See
// main.cpp for an example of using this. If you use this binding you'll need to
// call 4 functions: ImGui_ImplXXXX_Init(), ImGui_ImplXXXX_NewFrame(),
// ImGui::Render() and ImGui_ImplXXXX_Shutdown(). If you are new to ImGui, see
// examples/README.txt and documentation at the top of imgui.cpp.
// https://github.com/ocornut/imgui

#ifndef IMGUI_IMPL_BGFX_H
#define IMGUI_IMPL_BGFX_H

/* DLL Export/Import */
#ifdef _WIN32
    #ifdef ENGINE_EXPORTS
        #define IMGUI_BGFX_API __declspec(dllexport)
    #else
        #define IMGUI_BGFX_API __declspec(dllimport)
    #endif
#else
    #define IMGUI_BGFX_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

IMGUI_BGFX_API void ImGui_Implbgfx_Init(int view);
IMGUI_BGFX_API void ImGui_Implbgfx_Shutdown();
IMGUI_BGFX_API void ImGui_Implbgfx_NewFrame();
IMGUI_BGFX_API void ImGui_Implbgfx_RenderDrawLists(struct ImDrawData* draw_data);

// Use if you want to reset your rendering device without losing ImGui state.
IMGUI_BGFX_API void ImGui_Implbgfx_InvalidateDeviceObjects();
IMGUI_BGFX_API bool ImGui_Implbgfx_CreateDeviceObjects();

#ifdef __cplusplus
}
#endif

#endif /* IMGUI_IMPL_BGFX_H */
