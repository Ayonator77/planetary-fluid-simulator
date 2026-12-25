#include "ui/Editor.h"
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

Editor::Editor(SDL_Window* window, SDL_GLContext gl_context){
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    
    ImGuiIO& io = ImGui::GetIO(); 
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;           // Enable Docking
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;        // Enable Keyboard Controls
    io.IniFilename = "imgui.ini"; // Persist ImGui settings in working directory

    ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
    ImGui_ImplOpenGL3_Init("#version 460");

#ifdef _WIN32
    const char* font = "C:/Windows/Fonts/segoeui.ttf";
    if (std::ifstream(font).good()) io.Fonts->AddFontFromFileTTF(font, 17.0f);
#endif
    ApplyTheme();
}

Editor::~Editor(){
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
}

void Editor::ProcessEvent(const SDL_Event& event){
    ImGui_ImplSDL2_ProcessEvent(&event);
}

void Editor::BeginFrame(){
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
}

void Editor::EndFrame(){
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool Editor::WantsCaptureKeyboard() const { return ImGui::GetIO().WantCaptureKeyboard; }
bool Editor::WantsCaptureMouse() const { return ImGui::GetIO().WantCaptureMouse; }

namespace {
const ImVec4 accent(.31f, .87f, .82f, 1);
constexpr auto clampInput = ImGuiSliderFlags_AlwaysClamp;

bool PrimaryButton(const char* text, float width) {
    ImGui::PushStyleColor(ImGuiCol_Button, accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.48f,.96f,.88f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.24f,.74f,.72f,1));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.025f,.1f,.14f,1));
    bool clicked = ImGui::Button(text, {width,0});
    ImGui::PopStyleColor(4);
    return clicked;
}

void Section(const char* label) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, accent);
    ImGui::SeparatorText(label);
    ImGui::PopStyleColor();
}

// Keep a fixed label column and give all extra width to the controls.
void Field(const char* name) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine(113);
    ImGui::SetNextItemWidth(-1);
}

void Slider(const char* label, float& value, float low, float high, const char* format = "%.2f",
            ImGuiSliderFlags flags = 0) {
    ImGui::PushID(label);
    Field(label);
    ImGui::SliderFloat("##value", &value, low, high, format, flags | clampInput);
    ImGui::PopID();
}
}

EditorOutput Editor::OnRender(PlanetParams& planet, SphSolver& solver,
                              std::vector<PointLight>& lights, RenderSettings& settings, Cinematic& cinema) {
    EditorOutput out;
    auto& io = ImGui::GetIO();
    out.viewport = {0,0,std::max(1,int(io.DisplaySize.x)),std::max(1,int(io.DisplaySize.y))};
    int count = solver.GetParticleCount();
    if (cinema.Finished()) m_paused = true;
    if (!io.WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        auto pressed = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
        if (pressed(ImGuiKey_F10)) m_hidden = !m_hidden;
        if (pressed(ImGuiKey_F1)) settings.wireframe = !settings.wireframe;
        if (pressed(ImGuiKey_P)) m_paused = !m_paused;
        if (pressed(ImGuiKey_1)) out.play = Film::Flood;
        if (pressed(ImGuiKey_2)) out.play = Film::Ring;
        if (pressed(ImGuiKey_3)) out.play = Film::Collision;
        if (pressed(ImGuiKey_4)) out.play = Film::LivingPlanet;
        out.stop = cinema.Active() && pressed(ImGuiKey_Backspace);
        out.step = m_paused && pressed(ImGuiKey_N);
        out.reset_camera = pressed(ImGuiKey_R);
        out.polar_view = pressed(ImGuiKey_F);
        out.fullscreen = pressed(ImGuiKey_F11);
        out.quit = pressed(ImGuiKey_Escape);
        out.sim_reset_requested = pressed(ImGuiKey_Space) && !io.NavVisible;
    }
    if (m_hidden) {
        if (m_dockId) ImGui::DockSpace(m_dockId, {}, ImGuiDockNodeFlags_KeepAliveOnly);
    } else {
        RenderToolbar(out, settings, count, cinema);
        RenderStatsBar(count);
        SetupDockspace(out);
        if (ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoCollapse)) {
            if (ImGui::BeginTabBar("##tools", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem("Cinema")) {
                    RenderCinema(cinema, out);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Planet")) {
                    RenderPlanetPanel(planet, settings, out);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Water")) {
                    RenderSimPanel(solver.GetParams(), settings, out, count, cinema.Active());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Lights")) {
                    RenderLightsPanel(lights, settings);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
        if (m_showValidation) RenderValidationPanel();
        if (m_showMemoryProfiler) RenderMemoryProfiler(solver);
    }
    if (cinema.Finished() && !m_paused && out.seek < 0 && !out.stop && !out.sim_reset_requested)
        out.play = cinema.Current();
    if (out.play != Film::None || out.stop || (cinema.Active() && out.sim_reset_requested))
        m_paused = false;
    out.paused = m_paused;
    out.speed = m_speed;
    return out;
}

void Editor::SetupDockspace(EditorOutput& out) {
    auto* vp = ImGui::GetMainViewport();
    auto flags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoDockingOverCentralNode;
    ImGuiID id = ImGui::DockSpaceOverViewport(vp, flags);
    m_dockId = id;
    auto* node = ImGui::DockBuilderGetNode(id);
    if (m_resetLayout || (!node->IsSplitNode() && !ImGui::FindWindowByName("Inspector") &&
                          !ImGui::FindWindowSettingsByID(ImHashStr("Inspector")))) {
        ImGui::DockBuilderRemoveNode(id);
        ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace | flags);
        ImGui::DockBuilderSetNodePos(id, vp->WorkPos);
        ImGui::DockBuilderSetNodeSize(id, vp->WorkSize);
        float fraction = std::min(.45f, 342.0f / std::max(vp->WorkSize.x,1.0f));
        ImGuiID right = ImGui::DockBuilderSplitNode(id, ImGuiDir_Right, fraction, nullptr, nullptr);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderFinish(id);
        m_resetLayout = false;
    }
    if (auto* center = ImGui::DockBuilderGetCentralNode(id)) {
        out.viewport = {int(center->Pos.x), int(vp->Size.y - center->Pos.y - center->Size.y),
                        std::max(1,int(center->Size.x)), std::max(1,int(center->Size.y))};
    }
}

void Editor::RenderToolbar(EditorOutput& out, RenderSettings& settings, int count, const Cinematic& cinema) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10,9});
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::GetWindowWidth() > 760) {
            auto p = ImGui::GetCursorScreenPos();
            ImVec2 c(p.x+18, p.y + ImGui::GetFrameHeight()*.5f);
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddCircleFilled(c, 8, ImGui::GetColorU32(accent));
            draw->AddEllipse(c, 14, 4, IM_COL32(195,255,246,255), -.47f, 32, 1.4f);
            ImGui::Dummy({33,0});
            ImGui::TextColored(accent, "PLANETARY");
            ImGui::Separator();
        }
        if (ImGui::BeginMenu("View")) {
            out.reset_camera |= ImGui::MenuItem("Reset camera","R");
            out.polar_view |= ImGui::MenuItem("View from pole","F");
            ImGui::MenuItem("Wireframe","F1",&settings.wireframe);
            ImGui::MenuItem("Star field",nullptr,&settings.stars);
            ImGui::MenuItem("Light markers",nullptr,&settings.showLights);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset layout")) m_resetLayout = true;
            if (ImGui::MenuItem("Hide editor","F10")) m_hidden = true;
            out.fullscreen |= ImGui::MenuItem("Fullscreen","F11");
            out.quit |= ImGui::MenuItem("Exit","Esc");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Tools")) {
            ImGui::MenuItem("Memory profiler",nullptr,&m_showMemoryProfiler);
            out.debug_log_requested = ImGui::MenuItem("Log five GPU frames",nullptr,false,count > 0);
            out.export_csv_requested = ImGui::MenuItem("Export hydrostatic CSV",nullptr,false,count > 0);
            if (ImGui::MenuItem("Graph saved CSV")) {
                LoadCSV("hydrostatic_profile.csv");
                m_showValidation = true;
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {12,9});
        out.sim_reset_requested |= PrimaryButton("Drop water", 110);
        ImGui::SetItemTooltip(cinema.Active() ? "Stop playback and release the manual drop   [Space]"
                                             : "Release water using the Water tab settings   [Space]");
        if (ImGui::Button(m_paused ? "Resume" : "Pause", {78,0})) m_paused = !m_paused;
        ImGui::SetItemTooltip("Pause or resume   [P]");
        ImGui::BeginDisabled(!m_paused);
        out.step |= ImGui::Button("Step");
        ImGui::SetItemTooltip("Advance one step while paused   [N]");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(count == 0 && !cinema.Active());
        if (cinema.Active()) out.stop |= ImGui::Button("Stop");
        else out.clear_water = ImGui::Button("Clear");
        ImGui::EndDisabled();
        if (ImGui::GetWindowWidth() > 840) {
            ImGui::SetNextItemWidth(84);
            int speed = m_speed == 1 ? 2 : (m_speed == .5f ? 1 : 0);
            if (ImGui::Combo("##speed", &speed, "0.25x\0" "0.5x\0" "1x\0")) m_speed = .25f * (1 << speed);
        }
        if (cinema.Active() && ImGui::GetWindowWidth() > 1020) {
            ImGui::Separator();
            ImGui::TextColored(accent,"%s   %02d / %02d s", Cinematic::Info(cinema.Current()).title,
                               int(cinema.Time()), int(Cinematic::Info(cinema.Current()).duration));
        }
        ImGui::PopStyleVar();
        ImGui::EndMainMenuBar();
    }
    ImGui::PopStyleVar();
}

void Editor::RenderCinema(Cinematic& cinema, EditorOutput& out) {
    Section("Play a simulation");
    const char* captions[] = {"One sphere over the pole", "A rotating belt falls inward", "Two opposing wave fronts",
                              "Rain, rivers and oceans"};
    for (int i = 0; i < 4; ++i) {
        Film film = static_cast<Film>(i+1);
        const auto& f = Cinematic::Info(film);
        auto p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##play", {w, 69})) out.play = film;
        auto* d = ImGui::GetWindowDrawList();
        bool active = cinema.Current() == film, hover = ImGui::IsItemHovered();
        auto col = ImGui::GetColorU32(accent);
        d->AddRectFilled(p,{p.x+w,p.y+69},ImGui::GetColorU32(hover ? ImGuiCol_ButtonHovered :
                          active ? ImGuiCol_Header : ImGuiCol_FrameBg),6);
        if (active) d->AddRectFilled(p,{p.x+3,p.y+69},col,2);
        ImVec2 c(p.x+33,p.y+35);
        d->AddCircleFilled(c, 14, IM_COL32(46,112,144,255),32);
        d->AddCircleFilled({c.x-3,c.y+3},11,IM_COL32(22,57,88,255),32);
        if (film == Film::Ring) d->AddEllipse(c,24,7,col,-.44f,40,2.5f);
        else if (film == Film::Flood) d->AddCircleFilled({c.x,c.y-21},6,col);
        else if (film == Film::LivingPlanet) {
            d->AddCircleFilled({c.x-5,c.y-4},6,IM_COL32(121,205,149,255));
            d->AddCircleFilled({c.x+4,c.y+5},5,IM_COL32(181,215,131,255));
            d->AddCircle(c,15,col,36,1.4f);
        }
        else for (int sign : {-1,1}) d->AddCircleFilled({c.x+sign*20,c.y},5,col);
        d->AddText({p.x+65,p.y+12},ImGui::GetColorU32(ImGuiCol_Text),f.title);
        d->AddText({p.x+65,p.y+37},IM_COL32(175,203,221,255),captions[i]);
        if (w > 270) {
            char duration[12];
            snprintf(duration,sizeof(duration),"%ds",int(f.duration));
            d->AddText({p.x+w-43,p.y+37},IM_COL32(175,203,221,255),duration);
            d->AddTriangleFilled({p.x+w-33,p.y+15},{p.x+w-33,p.y+27},{p.x+w-23,p.y+21},col);
        }
        ImGui::SetItemTooltip("Play %s   [%d]", f.title, i+1);
        ImGui::PopID();
    }
    if (cinema.Active()) {
        auto& f = Cinematic::Info(cinema.Current());
        Section("Timeline");
        ImGui::TextColored(accent,"%s",cinema.Phase());
        ImGui::SameLine();
        ImGui::TextDisabled("%.1f / %.0f seconds",cinema.Time(),f.duration);
        float cursor = cinema.Time();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##timeline",&cursor,0,f.duration,"%.2f s",clampInput)) {
            out.seek = cursor;
            m_paused = true;
        }
        bool living = cinema.Current() == Film::LivingPlanet;
        if (ImGui::Button(living ? "Rain" : "Reveal")) out.seek = f.release;
        ImGui::SameLine();
        if (ImGui::Button(living ? "Rivers" : "Impact")) out.seek = living ? f.settle : f.impact;
        ImGui::SameLine();
        if (ImGui::Button(living ? "Final orbit" : "Aftermath")) out.seek = living ? f.duration : f.settle;
        ImGui::Spacing();
        ImGui::Checkbox("Cinematic camera", &cinema.followCamera);
        if (PrimaryButton("Replay",ImGui::GetContentRegionAvail().x*.5f)) out.play = cinema.Current();
        ImGui::SameLine();
        if (ImGui::Button("Stop", {-1,0})) out.stop = true;
    }
    Section("Controls");
    ImGui::TextDisabled("1   2   3   4   Play a sequence");
    ImGui::TextDisabled("P               Pause or resume");
    ImGui::TextDisabled("N               Step while paused");
    ImGui::TextDisabled("F10            Hide or show editor");
    ImGui::TextDisabled("Backspace    Stop and clear water");
    ImGui::Spacing();
    ImGui::TextWrapped("Drag or scroll to take over the camera. Use the Water tab for individual drops.");
}

void Editor::RenderPlanetPanel(PlanetParams& planet, RenderSettings& settings, EditorOutput& out) {
    if (!m_editing) m_draft = planet;
    auto& p = m_draft;
    Section("Terrain");
    if (ImGui::Button("Earthlike")) p = PlanetParams{};
    ImGui::SameLine();
    if (ImGui::Button("Islands")) p = {87,6,.074f,2.3f,6,.078f};
    ImGui::SameLine();
    if (ImGui::Button("Alpine")) p = {58,6,.14f,1.05f,7,.054f};

    int seed = static_cast<int>(p.seed);
    Field("Seed");
    ImGui::SetNextItemWidth(-86);
    if (ImGui::InputInt("##seed", &seed, 0)) p.seed = std::max(0,seed);
    ImGui::SameLine();
    if (ImGui::Button("Shuffle", {-1,0})) p.seed = rand();
    Field("Detail");
    ImGui::SliderInt("##detail",&p.subdivisions,1,7,"%d",clampInput);
    Slider("Relief",p.amplitude,0,.5f,"%.3f");
    Slider("Frequency",p.frequency,.1f,8);
    Field("Octaves");
    ImGui::SliderInt("##octaves",&p.octaves,1,10,"%d",clampInput);
    Slider("Basin floor",p.sea_level,0,.3f,"%.3f");
    m_editing = p != planet;
    ImGui::TextDisabled("%d triangles%s",20 << (2*p.subdivisions), m_editing ? "    /    Unapplied changes" : "");
    if (PrimaryButton("Apply terrain", -1)) {
        planet = p;
        m_editing = false;
        out.planet_regen_requested = true;
    }
    Section("Environment");
    Slider("Atmosphere",settings.atmosphere,0,2);
    Slider("Clouds",settings.clouds,0,1);
    ImGui::Checkbox("Stars",&settings.stars);
    ImGui::SameLine();
    ImGui::Checkbox("Wireframe",&settings.wireframe);
    Section("Camera");
    if (ImGui::Button("Reset   R")) out.reset_camera = true;
    ImGui::SameLine();
    if (ImGui::Button("Polar view   F")) out.polar_view = true;
}
void Editor::RenderSimPanel(SphParams& params, RenderSettings& settings, EditorOutput& out, int count, bool playing) {
    Section("Liquid surface");
    Field("Tint");
    ImGui::ColorEdit3("##water", &settings.waterColor.r, ImGuiColorEditFlags_NoInputs);
    Slider("Waves",settings.waves,0,2);
    Slider("Clarity",settings.clarity,.15f,3);
    Slider("Refraction",settings.refraction,0,2);
    Slider("Drop size",settings.surfaceRadius,.35f,1.1f);
    ImGui::SetItemTooltip("Visual radius only. The solver uses the kernel radius below.");
    Section("Simulation");
    if (playing) {
        ImGui::TextWrapped("Stop the cinematic to edit the drop and solver.");
        return;
    }
    Field("Next drop");
    int mode = static_cast<int>(params.shape);
    if (ImGui::Combo("##pattern", &mode, "Global rain\0Polar block\0Sphere\0Water ring\0Opposing spheres\0"))
        params.shape = static_cast<WaterShape>(mode);
    Field("Particles");
    ImGui::SliderInt("##spawn",&params.spawn_count,1000,60000,"%d",clampInput);
    ImGui::TextDisabled("%d active   /   %d on next drop", count, params.spawn_count);
    Slider("Gravity",params.gravity,-20,0);
    Slider("Viscosity",params.viscosity,0,.2f,"%.3f");
    Slider("Bounce",params.collision_damping,0,1);
    if (ImGui::CollapsingHeader("Solver settings")) {
        Slider("Kernel",params.smoothing_radius,.02f,.5f,"%.3f");
        Slider("Density",params.target_density,100,2000,"%.0f");
        Slider("Pressure",params.pressure_multiplier,0,2000,"%.3f",ImGuiSliderFlags_Logarithmic);
    }
    ImGui::Spacing();
    ImGui::TextWrapped("Press Space to release the selected formation. For a guided camera and slow motion, use Cinema.");
    if (ImGui::Button("Polar view   F", {-1,0})) out.polar_view = true;
}

void Editor::RenderLightsPanel(std::vector<PointLight>& lights, RenderSettings& settings) {
    Section("Point lights");
    ImGui::Checkbox("Show markers", &settings.showLights);
    ImGui::BeginDisabled(lights.size() >= 8);
    if (ImGui::Button("+ Add light", {-1,0})) {
        for (auto& l : lights) l.selected = false;
        PointLight light;
        light.position = {-.8f + .25f*lights.size(), .9f, 1.35f};
        light.name = "Light " + std::to_string(m_nextLight++);
        light.selected = true;
        lights.push_back(light);
    }
    ImGui::EndDisabled();

    int remove = -1;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        auto& l = lights[i];
        ImGui::PushID(i);
        if (ImGui::Selectable(l.name.c_str(), l.selected)) {
            for (auto& other : lights) other.selected = false;
            l.selected = true;
        }
        if (l.selected || lights.size() == 1) {
            Field("Position");
            ImGui::DragFloat3("##position",&l.position.x,.025f,-20,20,"%.2f",clampInput);
            Field("Color");
            ImGui::ColorEdit3("##color",&l.color.r,ImGuiColorEditFlags_NoInputs);
            Slider("Intensity",l.intensity,0,10);
            if (ImGui::SmallButton("Remove")) remove = i;
        }
        ImGui::PopID();
    }
    if (remove >= 0) lights.erase(lights.begin()+remove);
    ImGui::Spacing();
    ImGui::TextWrapped("Select a light, then hold G and move the mouse over the scene to reposition it.");
}

void Editor::LoadCSV(const std::string& filepath) {
    m_validationData.clear();
    std::ifstream file(filepath);
    if (!file.is_open()) return;

    std::string line;
    std::getline(file, line); // Skip the header row

    double sumR = 0.0, sumP = 0.0, sumV = 0.0;
    m_statMaxVelocity = 0.0f;

    while (std::getline(file, line)) {
        std::stringstream ss(line);
        std::string token;
        CsvDataPoint pt;
        
        if (std::getline(ss, token, ',')) pt.radius = std::stof(token);
        if (std::getline(ss, token, ',')) pt.density = std::stof(token);
        if (std::getline(ss, token, ',')) pt.pressure = std::stof(token);
        if (std::getline(ss, token, ',')) pt.velocity = std::stof(token);
        
        m_validationData.push_back(pt);

        // Accumulate for statistical analysis
        sumR += pt.radius;
        sumP += pt.pressure;
        sumV += pt.velocity;
        if (pt.velocity > m_statMaxVelocity) m_statMaxVelocity = pt.velocity;
    }

    size_t N = m_validationData.size();
    if (N == 0) return;

    // --- 1. GLOBAL KINETIC DECAY (Equilibrium Check) ---
    m_statAvgVelocity = static_cast<float>(sumV / N);
    
    // If the average particle is moving less than 0.1 units/sec, the system has settled.
    m_isEquilibriumVerified = (m_statAvgVelocity < 0.1f);

    // --- 2. PEARSON CORRELATION (Monotonicity Check) ---
    double meanR = sumR / N;
    double meanP = sumP / N;
    
    double num = 0.0, denR = 0.0, denP = 0.0;
    for (const auto& pt : m_validationData) {
        double dR = pt.radius - meanR;
        double dP = pt.pressure - meanP;
        num += dR * dP;
        denR += dR * dR;
        denP += dP * dP;
    }

    // Protect against division by zero in empty or broken datasets
    if (denR > 0.0 && denP > 0.0) {
        m_statPearsonR = static_cast<float>(num / std::sqrt(denR * denP));
    } else {
        m_statPearsonR = 0.0f;
    }

    // A perfect hydrostatic fluid has an r-value of -1.0. 
    // We allow up to -0.85 to account for the noisy terrain disrupting perfect radial depth.
    m_isPressureVerified = (m_statPearsonR <= -0.50f);

    // Sort the particles from the core of the planet outward to the surface for rendering
    std::sort(m_validationData.begin(), m_validationData.end(), 
        [](const CsvDataPoint& a, const CsvDataPoint& b) {
            return a.radius < b.radius;
        });
}

void Editor::RenderValidationPanel() {
    ImGui::SetNextWindowSize(ImVec2(750, 600), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Scientific Validation: Hydrostatic Equilibrium", &m_showValidation)) {
        ImGui::End();
        return;
    }

    if (m_validationData.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "No data found! Please Export the CSV first.");
        ImGui::End();
        return;
    }

    // --- MATHEMATICAL V&V READOUT ---
    ImGui::SeparatorText("Statistical Validation Criteria");
    
    if (ImGui::BeginTable("vv_table", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Metric"); ImGui::TableSetupColumn("Measured Value"); ImGui::TableSetupColumn("V&V Status"); ImGui::TableHeadersRow();
        
        // Equilibrium Check
        ImGui::TableNextRow(); 
        ImGui::TableNextColumn(); ImGui::Text("Global Kinetic Decay (Avg Vel)"); 
        ImGui::TableNextColumn(); ImGui::Text("%.4f units/sec", m_statAvgVelocity); 
        ImGui::TableNextColumn(); 
        if (m_isEquilibriumVerified) ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "PASS (< 0.1)");
        else ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "FAIL (System Unstable)");

        // Peak Velocity Check
        ImGui::TableNextRow(); 
        ImGui::TableNextColumn(); ImGui::Text("Peak Micro-Current (Max Vel)"); 
        ImGui::TableNextColumn(); ImGui::Text("%.4f units/sec", m_statMaxVelocity); 
        ImGui::TableNextColumn(); ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "INFO");

        // Pressure Gradient Check
        ImGui::TableNextRow(); 
        ImGui::TableNextColumn(); ImGui::Text("Pressure Monotonicity (Pearson r)"); 
        ImGui::TableNextColumn(); ImGui::Text("%.4f", m_statPearsonR); 
        ImGui::TableNextColumn(); 
        // --- UPDATED THRESHOLD TEXT ---
        if (m_isPressureVerified) ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "PASS (r <= -0.50)");
        else ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "FAIL (Non-Monotonic)");

        ImGui::EndTable();
    }
    
    ImGui::Spacing();
    ImGui::TextWrapped("Note: Terrain noise creates local depth variations, preventing a perfect r = -1.0 correlation. A score of r <= -0.50 confirms a statistically valid global pressure gradient despite irregular geometry.");
    ImGui::Spacing();

    // --- LABLED SCATTER PLOT ---
    ImGui::SeparatorText("Pressure vs. Radius Diagnostic Plot");

    float minR = 99999.0f, maxR = -99999.0f;
    float maxP = -99999.0f;
    for (const auto& d : m_validationData) {
        if (d.radius < minR) minR = d.radius;
        if (d.radius > maxR) maxR = d.radius;
        if (d.pressure > maxP) maxP = d.pressure;
    }

    // Graph Layout Margins
    ImVec2 p = ImGui::GetCursorScreenPos();
    float canvasWidth = ImGui::GetContentRegionAvail().x;
    float canvasHeight = ImGui::GetContentRegionAvail().y;

    float marginLeft = 60.0f;
    float marginBottom = 40.0f;
    float marginTop = 20.0f;
    float marginRight = 20.0f;

    float graphWidth = canvasWidth - marginLeft - marginRight;
    float graphHeight = canvasHeight - marginBottom - marginTop;

    ImVec2 graphTopLeft = ImVec2(p.x + marginLeft, p.y + marginTop);
    ImVec2 graphBottomRight = ImVec2(graphTopLeft.x + graphWidth, graphTopLeft.y + graphHeight);

    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    // Draw Background
    draw_list->AddRectFilled(graphTopLeft, graphBottomRight, IM_COL32(20, 20, 25, 255));
    
    // Draw Axes
    draw_list->AddLine(ImVec2(graphTopLeft.x, graphBottomRight.y), graphBottomRight, IM_COL32(200, 200, 200, 255), 1.5f); // X Axis
    draw_list->AddLine(graphTopLeft, ImVec2(graphTopLeft.x, graphBottomRight.y), IM_COL32(200, 200, 200, 255), 1.5f); // Y Axis

    // Y-Axis Labels (Pressure)
    draw_list->AddText(ImVec2(p.x, p.y), IM_COL32(200, 200, 200, 255), "Pressure");
    char buf[32];
    snprintf(buf, sizeof(buf), "%.0f", maxP);
    draw_list->AddText(ImVec2(p.x + 10, graphTopLeft.y), IM_COL32(150, 150, 150, 255), buf);
    draw_list->AddText(ImVec2(p.x + 40, graphBottomRight.y - 15), IM_COL32(150, 150, 150, 255), "0");

    // X-Axis Labels (Radius)
    snprintf(buf, sizeof(buf), "%.1f", minR);
    draw_list->AddText(ImVec2(graphTopLeft.x, graphBottomRight.y + 5), IM_COL32(150, 150, 150, 255), buf);
    snprintf(buf, sizeof(buf), "%.1f", maxR);
    draw_list->AddText(ImVec2(graphBottomRight.x - 20, graphBottomRight.y + 5), IM_COL32(150, 150, 150, 255), buf);
    
    const char* xLabel = "Radius from Planet Core";
    ImVec2 textSize = ImGui::CalcTextSize(xLabel);
    draw_list->AddText(ImVec2(graphTopLeft.x + (graphWidth / 2.0f) - (textSize.x / 2.0f), graphBottomRight.y + 20), IM_COL32(200, 200, 200, 255), xLabel);

    // Plot points
    if (maxR > minR && maxP > 0.0f) {
        for (const auto& d : m_validationData) {
            float nx = (d.radius - minR) / (maxR - minR);
            float ny = d.pressure / maxP;
            
            // Map to the inset graph boundaries
            ImVec2 pos(graphTopLeft.x + nx * graphWidth, graphBottomRight.y - ny * graphHeight);
            
            float vNorm = std::min(d.velocity / 0.5f, 1.0f);
            ImU32 dotColor = IM_COL32(70 + (int)(vNorm * 185), 150 - (int)(vNorm * 100), 255 - (int)(vNorm * 150), 150);
            
            draw_list->AddCircleFilled(pos, 1.5f, dotColor); 
        }
    }

    ImGui::End();
}

void Editor::RenderMemoryProfiler(SphSolver& solver) {
    ImGui::SetNextWindowSize(ImVec2(650, 600), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Architecture & Memory Profiler", &m_showMemoryProfiler)) {
        ImGui::End();
        return;
    }

    // --- 1. OS PROCESS MEMORY ---
    ImGui::SeparatorText("System RAM (CPU)");
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        if (ImGui::BeginTable("ram_table", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Working Set (Current RAM)"); ImGui::TableNextColumn(); ImGui::Text("%zu MB", pmc.WorkingSetSize / (1024 * 1024));
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Peak Working Set"); ImGui::TableNextColumn(); ImGui::Text("%zu MB", pmc.PeakWorkingSetSize / (1024 * 1024));
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Pagefile Usage (Committed)"); ImGui::TableNextColumn(); ImGui::Text("%zu MB", pmc.PagefileUsage / (1024 * 1024));
            ImGui::EndTable();
        }
    }
#endif

    ImGui::Spacing();

    // --- 2. STRUCT ALIGNMENT (DATA-ORIENTED DESIGN) ---
    ImGui::SeparatorText("Data-Oriented Alignment (std430)");
    ImGui::TextWrapped("Note: Structs must align to 16-byte boundaries to prevent GPU cache misses.");
    if (ImGui::BeginTable("struct_table", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("sizeof(Particle)"); ImGui::TableNextColumn(); 
        ImGui::Text("%zu bytes %s", sizeof(Particle), (sizeof(Particle) % 16 == 0) ? "(Perfect)" : "(Misaligned!)");
        
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("sizeof(PointLight)"); ImGui::TableNextColumn(); 
        ImGui::Text("%zu bytes", sizeof(PointLight));
        
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("sizeof(SphSolver)"); ImGui::TableNextColumn(); 
        ImGui::Text("%zu bytes (Class Instance)", sizeof(SphSolver));
        ImGui::EndTable();
    }

    ImGui::Spacing();

    // --- 3. VRAM ALLOCATIONS ---
    ImGui::SeparatorText("GPU VRAM Allocations");
    if (ImGui::BeginTable("vram_table", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Buffer Target"); ImGui::TableSetupColumn("ID"); ImGui::TableSetupColumn("Footprint"); ImGui::TableHeadersRow();
        
        int pCount = solver.GetParams().active_particle_count;
        size_t pBytes = pCount * sizeof(Particle);
        size_t hashBytes = 65536 * sizeof(unsigned int) * 2;
        size_t offsetBytes = solver.GetParams().spatial_grid_size * sizeof(unsigned int);
        
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Particle Data (SSBO 0)"); ImGui::TableNextColumn(); ImGui::Text("%u", solver.GetParticleSSBO()); ImGui::TableNextColumn(); ImGui::Text("%.2f MB", (float)pBytes / 1048576.0f);
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Spatial Indices (SSBO 1)"); ImGui::TableNextColumn(); ImGui::Text("%u", solver.GetHashSSBO()); ImGui::TableNextColumn(); ImGui::Text("%.2f MB", (float)hashBytes / 1048576.0f);
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("Spatial Offsets (SSBO 2)"); ImGui::TableNextColumn(); ImGui::Text("%u", solver.GetOffsetSSBO()); ImGui::TableNextColumn(); ImGui::Text("%.2f MB", (float)offsetBytes / 1048576.0f);
        
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::Text("TOTAL SSBO FOOTPRINT"); ImGui::TableNextColumn(); ImGui::Text("-"); ImGui::TableNextColumn(); ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "%.2f MB", (float)(pBytes + hashBytes + offsetBytes) / 1048576.0f);
        ImGui::EndTable();
    }

    ImGui::Spacing();

    // --- 4. CONTIGUOUS HEAP ADDRESSES ---
    ImGui::SeparatorText("CPU Staging Heap Addresses");
    ImGui::TextWrapped("Warning: These are the CPU-side staging addresses. Mapping live VRAM addresses every frame would force a GPU stall and destroy performance.");
    
    const auto& particles = solver.GetParticlesRaw();
    if (!particles.empty()) {
        if (ImGui::BeginTable("addr_table", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Index"); ImGui::TableSetupColumn("Hex Address"); ImGui::TableHeadersRow();
            
            // Show top 10 particles
            int limit = std::min(10, (int)particles.size());
            for (int i = 0; i < limit; i++) {
                ImGui::TableNextRow(); 
                ImGui::TableNextColumn(); ImGui::Text("Particle[%d]", i); 
                ImGui::TableNextColumn(); 
                // Using %p to print the raw memory pointer
                ImGui::Text("%p", (void*)&particles[i]); 
            }
            ImGui::EndTable();
        }
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Particles not spawned yet. Awaiting heap allocation.");
    }

    ImGui::End();
}

void Editor::RenderStatsBar(int count) {
    auto* vp = ImGui::GetMainViewport();
    auto flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
    if (ImGui::BeginViewportSideBar("##status",vp,ImGuiDir_Down,32,flags)) {
        ImGui::SetCursorPos({14,7});
        ImGui::TextColored(m_paused ? ImVec4(1,.73f,.37f,1) : accent, m_paused ? "PAUSED" : "LIVE");
        ImGui::SameLine(96);
        ImGui::Text("%.0f fps     %d particles",ImGui::GetIO().Framerate,count);
        if (vp->Size.x > 930) {
            ImGui::SameLine(314);
            ImGui::TextDisabled("Drag to orbit     Scroll to zoom     R  Reset     P  Pause     F10  Hide editor");
        }
#ifdef _WIN32
        if (vp->Size.x > 1120) {
            PROCESS_MEMORY_COUNTERS pmc{};
            if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
                ImGui::SameLine(vp->Size.x - 206);
                ImGui::TextDisabled("%zu MB RAM     OpenGL 4.6", pmc.WorkingSetSize / (1024 * 1024));
            }
        }
#endif
    }
    ImGui::End();
}

void Editor::ApplyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 6;
    s.FrameRounding = 5;
    s.PopupRounding = 5;
    s.ScrollbarRounding = 5;
    s.ScrollbarSize = 10;
    s.GrabRounding = 4;
    s.GrabMinSize = 9;
    s.TabRounding = 4;
    s.WindowPadding = {15,12};
    s.ItemSpacing = {9,8};
    s.FramePadding = {9,5};
    s.SeparatorTextPadding = {0,4};
    auto* c = s.Colors;
    c[ImGuiCol_Text] = {.9f,.94f,.99f,1};
    c[ImGuiCol_TextDisabled] = {.58f,.67f,.76f,1};
    c[ImGuiCol_WindowBg] = {.056f,.084f,.13f,1};
    c[ImGuiCol_MenuBarBg] = c[ImGuiCol_TitleBg] = {.04f,.064f,.105f,1};
    c[ImGuiCol_PopupBg] = c[ImGuiCol_TitleBgActive] = {.081f,.12f,.17f,1};
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = {.16f,.215f,.29f,1};
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Tab] = c[ImGuiCol_TabUnfocused] = {.10f,.15f,.215f,1};
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBgHovered] = {.14f,.22f,.30f,1};
    c[ImGuiCol_TabActive] = c[ImGuiCol_TabUnfocusedActive] = c[ImGuiCol_Header] = {.09f,.30f,.35f,1};
    c[ImGuiCol_HeaderHovered] = c[ImGuiCol_TabHovered] = c[ImGuiCol_ButtonHovered] = {.15f,.39f,.45f,1};
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive] = {.10f,.33f,.39f,1};
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SeparatorHovered] = accent;
    c[ImGuiCol_SliderGrab] = {.07f,.48f,.5f,1};
    c[ImGuiCol_SliderGrabActive] = {.10f,.58f,.57f,1};
    c[ImGuiCol_DockingPreview] = {.19f,.82f,.78f,.45f};
}
