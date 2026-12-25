#pragma once
#include "core/Cinematic.h"
#include "core/PlanetParams.h"
#include "core/RenderSettings.h"
#include "core/PointLight.h"
#include <SDL2/SDL.h>
#include <vector>
#include "physics/SphParams.h"
#include "physics/SphSolver.h"
/*
Struct to hold the parsed csv rows
*/
struct CsvDataPoint{
   float radius, density, pressure, velocity;
};

/**
 * Output flags that the applicaiton reads each frame to act on UI events
 * Keeps the editor completly decoupled from the engine objects 
 */
struct EditorOutput
 {
    glm::ivec4 viewport{}; // OpenGL bottom-left origin
    Film play = Film::None;
    bool stop = false;
    float seek = -1;
    bool planet_regen_requested = false;
    bool sim_reset_requested = false;
    bool debug_log_requested = false;
    bool export_csv_requested = false;
    bool clear_water = false;
    bool step = false;
    bool reset_camera = false;
    bool polar_view = false;
    bool fullscreen = false;
    bool quit = false;
    bool paused = false;
    float speed = 1.0f;
 };
 
 /**
  * Owns full logic of ImGui lifecycle (init, frame, shutdown)
  * All panel logic is private to keep public API clean and minimal
  */
class Editor{
public:
   Editor(SDL_Window* window, SDL_GLContext gl_context);
   ~Editor();

   Editor(const Editor&) = delete; 
   Editor& operator=(const Editor&) = delete; 

   //Feed SDL events into ImGui
   void ProcessEvent(const SDL_Event& event);

   void BeginFrame();
   void EndFrame();

   //Build all panels. return flags for the application to act on
   EditorOutput OnRender(PlanetParams& planet, SphSolver& solver,
                         std::vector<PointLight>& lights, RenderSettings& settings, Cinematic& cinema);
   bool WantsCaptureMouse() const;
   bool WantsCaptureKeyboard() const;

private:
   void SetupDockspace(EditorOutput& output);
   void ApplyTheme();
   void RenderToolbar(EditorOutput& output, RenderSettings& settings, int count, const Cinematic& cinema);
   void RenderCinema(Cinematic& cinema, EditorOutput& output);
   void RenderPlanetPanel(PlanetParams& planet, RenderSettings& settings, EditorOutput& output);
   void RenderSimPanel(SphParams& params, RenderSettings& settings, EditorOutput& output, int count, bool playing);
   void RenderLightsPanel(std::vector<PointLight>& lights, RenderSettings& settings);
   void RenderStatsBar(int count);
   void LoadCSV(const std::string& filepath);
   void RenderValidationPanel();
   void RenderMemoryProfiler(SphSolver& solver);

   unsigned int m_dockId = 0;
   int m_nextLight = 1;
   bool m_resetLayout = false;
   bool m_hidden = false;
   bool m_paused = false;
   float m_speed = 1.0f;
   PlanetParams m_draft;
   bool m_editing = false;
   std::vector<CsvDataPoint> m_validationData;
   bool m_showValidation = false;
   bool m_showMemoryProfiler = false;
   float m_statAvgVelocity = 0.0f;
   float m_statMaxVelocity = 0.0f;
   float m_statPearsonR = 0.0f;
   bool m_isEquilibriumVerified = false;
   bool m_isPressureVerified = false;
};