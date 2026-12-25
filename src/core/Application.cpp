#include "core/Application.h"
#include <imgui.h>

Application::Application(const std::string& title, int width, int height)
    : m_isRunning(false), m_width(width), m_height(height) 
{
    m_context = std::make_unique<GraphicsContext>(title, width, height);
    SDL_GetWindowSize(m_context->GetWindow(), &m_width, &m_height);
    m_renderer = std::make_unique<Renderer>(m_width, m_height);
    m_editor = std::make_unique<Editor>(m_context->GetWindow(), m_context->GetGLContext());
    m_scene = std::make_unique<Scene>(m_width, m_height);
    m_isRunning = true;
}

Application::~Application() {
    // Release resources in strict reverse-initialization order
    m_scene.reset();
    m_editor.reset();
    m_renderer.reset();
    m_context.reset();
}

void Application::ProcessInput() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        m_editor->ProcessEvent(event);

        if (event.type == SDL_QUIT) m_isRunning = false;

        if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
            m_width = event.window.data1;
            m_height = event.window.data2;
        }
    }
    m_input.Update();
}

void Application::UpdateCamera(const EditorOutput& output) {
    auto& camera = m_scene->GetCamera();
    const auto& vp = output.viewport;
    if (output.reset_camera || output.polar_view) m_cinema.followCamera = false;
    if (output.reset_camera) camera = Camera(vp.z, vp.w);
    if (output.polar_view) camera.PolarView();
    camera.UpdateResolution(vp.z, vp.w);

    const auto& io = ImGui::GetIO();
    const float x = io.MousePos.x - vp.x;
    const float y = io.MousePos.y - (m_height - vp.y - vp.w);
    if (m_editor->WantsCaptureMouse() || x < 0 || y < 0 || x >= vp.z || y >= vp.w) return;

    if (io.MouseWheel != 0 || ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        m_cinema.followCamera = false;
    camera.ProcessMouseScroll(io.MouseWheel);
    if (m_settings.showLights && !m_editor->WantsCaptureKeyboard() && m_input.IsKeyHeld(SDL_SCANCODE_G)) {
        m_scene->DragSelectedLight(io.MouseDelta.x, io.MouseDelta.y);
    } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && m_settings.showLights) {
        m_scene->PickLight(2.0f * x / vp.z - 1.0f, 1.0f - 2.0f * y / vp.w);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        camera.ProcessMouseMovement(io.MouseDelta.x, -io.MouseDelta.y);
    }
}

void Application::run() {
    Uint64 last = SDL_GetPerformanceCounter();
    float time = 0.0f;
    auto& solver = m_scene->GetSphSolver();
    while (m_isRunning) {
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = float(now - last) / float(SDL_GetPerformanceFrequency());
        last = now;
        ProcessInput();
        if (SDL_GetWindowFlags(m_context->GetWindow()) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(30);
            continue;
        }

        m_editor->BeginFrame();
        auto out = m_editor->OnRender(m_scene->GetPlanetParams(), solver, m_scene->GetLights(), m_settings, m_cinema);
        if (out.quit) m_isRunning = false;
        if (out.fullscreen) {
            m_isFullscreen = !m_isFullscreen;
            SDL_SetWindowFullscreen(m_context->GetWindow(), m_isFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        }
        if (m_cinema.Active() && (out.stop || out.sim_reset_requested || out.planet_regen_requested)) {
            m_cinema.Stop(*m_scene);
            out.reset_camera = true;
        }
        if (out.planet_regen_requested) m_scene->RegeneratePlanet();
        if (out.play != Film::None) m_cinema.Play(*m_scene, out.play);
        if (out.seek >= 0) m_cinema.Seek(out.seek);
        UpdateCamera(out);
        if (out.sim_reset_requested) solver.Reset(m_scene->GetPlanetParams());
        if (out.clear_water) solver.Clear();
        if (out.debug_log_requested) solver.TriggerLogging();
        if (out.export_csv_requested) solver.ExportHydrostaticCSV();

        if (m_cinema.Active()) {
            const float elapsed = out.step ? 1.0f/60 : out.paused ? 0 : glm::min(dt,.10f)*out.speed;
            m_cinema.Advance(*m_scene,elapsed);
            m_cinema.FrameCamera(m_scene->GetCamera(), float(out.viewport.z)/out.viewport.w);
        } else if (!out.paused || out.step) {
            const float delta = out.step ? 0.016f : glm::min(dt, .016f) * out.speed;
            time += delta;
            solver.Update(delta, m_scene->GetPlanetParams());
        }
        auto render = m_settings;
        if (m_cinema.Active()) render.showLights = false;
        m_renderer->DrawScene(*m_scene, render, m_cinema.Active() ? m_cinema.Time() : time, out.viewport);
        m_editor->EndFrame();
        m_context->SwapBuffers();
    }
}
