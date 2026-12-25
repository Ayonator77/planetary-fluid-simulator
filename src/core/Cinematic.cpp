#include "core/Cinematic.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr float tick = .008f;
constexpr FilmInfo films[] = {
    {"", WaterShape::Rain, 0,0,0,0,0,0},
    {"The Great Flood", WaterShape::Sphere, 5,10,15,20,30,45},
    {"Water Ring", WaterShape::Ring, 2,5,12,16,21,28},
    {"Two Oceans Collide", WaterShape::Opposing, 3,7,11,17,23,32},
    {"Living Planet", WaterShape::Rain, 3,6,11,17,26,36}
};

// Seven beats shared by the camera path and the time remapping curve.
struct Beat {
    float second, physics;
    glm::vec4 orbit; // yaw, elevation, distance, target height
};
using Path = std::array<Beat,7>;

Path MakePath(Film film) {
    const auto& f = Cinematic::Info(film);
    if (film == Film::LivingPlanet) return {{
        {0,          0,    {-67,  8, 4.35,0}},
        {f.reveal,   0,    {-53, 14, 4.05,0}},
        {f.release,  .19f, {-41, 25, 3.85,0}},
        {f.impact,   .42f, {-19, 32, 3.40,0}},
        {f.flow,     .75f, {  4, 28, 2.86,0}},
        {f.settle,   .75f, { 17,  8, 2.19,0}},
        {f.duration, .75f, { 41, 14, 3.55,0}}
    }};
    if (film == Film::Ring) return {{
        {0,         0,    {-56,  9, 4.2,0}},
        {f.reveal,  0,    {-33, 15, 5.7,0}},
        {f.release, 0,    {-12, 26, 6.4,0}},
        {f.impact,  .83f, { 29, 34, 4.9,0}},
        {f.flow,    1.12f,{ 49, 12, 3.8,0}},
        {f.settle,  1.8f, { 80, 43, 3.5,0}},
        {f.duration,3.5f, {110, 27, 4.6,0}}
    }};
    if (film == Film::Collision) return {{
        {0,         0,    {-35, 28, 3.9,0}},
        {f.reveal,  0,    {-18, 19, 7.4,0}},
        {f.release, 0,    {  0, 10, 7.3,0}},
        {f.impact,  .45f, {  9,  7, 5.4,0}},
        {f.flow,    .89f, {  0, 26, 4.2,0}},
        {f.settle,  1.64f,{-10, 12, 3.45,0}},
        {f.duration,3.8f, {-82, 32, 4.5,0}}
    }};
    return {{
        {0,         0,    {-53, 14, 3.85,0}},
        {f.reveal,  0,    {-20,  7, 6.48,1.08}},
        {f.release, 0,    {  3,  3, 6.9,1.20}},
        {f.impact,  .45f, { 18,  6, 5.7,.86}},
        {f.flow,    .72f, { 34, 19, 3.95,.46}},
        {f.settle,  1.6f, { 75, 43, 3.55,0}},
        {f.duration,4.3f, {120, 28, 4.35,0}}
    }};
}

int Segment(const Path& path, float time) {
    int i = 0;
    while (i < 5 && time >= path[i+1].second) ++i;
    return i;
}
}

const FilmInfo& Cinematic::Info(Film film) {
    return films[static_cast<int>(film)];
}

const char* Cinematic::Phase() const {
    if (!Active()) return "Ready";
    if (Seeking()) return "Seeking";
    if (Finished()) return "Complete";
    if (m_film == Film::LivingPlanet) {
        const char* phases[] = {"Dry land", "First rain", "Runoff", "Rising seas", "River valleys", "Blue planet"};
        return phases[Segment(MakePath(m_film),m_time)];
    }
    const char* labels[] = {"Orbit", "Reveal", "Descent", "Impact", "Surge", "Aftermath"};
    return labels[Segment(MakePath(m_film),m_time)];
}

void Cinematic::Play(Scene& scene, Film film) {
    if (film == Film::None) return Stop(scene);
    auto& solver = scene.GetSphSolver();
    if (!Active()) m_manual = solver.GetParams();
    m_film = film;
    m_time = 0;
    m_ticks = 0;
    m_seeking = false;
    followCamera = true;
    const auto& planet = scene.GetPlanetParams();
    m_scale = (1.0f + std::max(planet.sea_level, 2.4f*planet.amplitude)) / (1.0f + 2.4f*PlanetParams{}.amplitude);
    solver.Clear();
    solver.GetParams() = SphParams{};
    solver.GetParams().shape = Info(film).shape;
    scene.EnableWatershed(film == Film::LivingPlanet);
    if (auto* water = scene.GetWatershed()) {
        water->Fill(0);
        solver.GetParams().spawn_count = 18000;
        solver.GetParams().smoothing_radius = .030f;
    }
}

void Cinematic::Stop(Scene& scene) {
    if (!Active()) return;
    auto& solver = scene.GetSphSolver();
    scene.EnableWatershed(false);
    solver.GetParams() = m_manual;
    solver.Clear();
    solver.opacity = solver.interpolation = 1;
    m_film = Film::None;
    m_time = 0;
    m_seeking = false;
}

void Cinematic::Seek(float seconds) {
    if (!Active()) return;
    m_time = std::clamp(seconds, 0.0f, Info(m_film).duration);
    m_seeking = true;
}

void Cinematic::Advance(Scene& scene, float seconds) {
    if (!Active()) return;
    const auto& f = Info(m_film);
    if (!m_seeking) m_time = std::min(f.duration, m_time + seconds);
    auto& solver = scene.GetSphSolver();
    if (auto* water = scene.GetWatershed()) {
        // Rain is simulated in the foreground. The long-term water budget is
        // evaluated directly at the playhead, including on backwards seeks.
        water->Fill(glm::smoothstep(f.release, f.settle, m_time));
    }
    if (m_time < f.reveal || (m_film == Film::LivingPlanet && m_time >= f.flow)) {
        solver.Clear();
        m_ticks = 0;
        m_seeking = false;
        return;
    }
    auto path = MakePath(m_film);
    int i = Segment(path, m_time);
    float t = (m_time - path[i].second) / (path[i+1].second - path[i].second);
    float steps = glm::mix(path[i].physics, path[i+1].physics, t) / tick;
    int target = int(std::ceil(steps));
    if (target < m_ticks || !solver.GetParticleCount()) {
        if (!scene.GetWatershed()) solver.GetParams().target_density = 24500.f;
        solver.Reset(scene.GetPlanetParams());
        m_ticks = 0;
    }
    // A backwards seek replays from the initial state. Bound the amount of
    // work per frame so dragging the timeline never blocks the event loop.
    for (int n=0; n < 8 && m_ticks < target; ++n) {
        // Start at the packed formation's rest density. Ease into the lower
        // ocean density at contact so pressure drives the spreading wave.
        float contact = path[3].physics;
        auto& params = solver.GetParams();
        if (!scene.GetWatershed()) params.target_density = glm::mix(24500.f, SphParams{}.target_density,
                                        glm::smoothstep(contact-.07f,contact+.15f,m_ticks*tick));
        solver.Update(tick, scene.GetPlanetParams());
        ++m_ticks;
    }
    m_seeking = m_ticks < target;
    solver.interpolation = m_seeking ? 1.0f : 1.0f - (target - steps);
    solver.opacity = glm::smoothstep(f.reveal, f.reveal+1.1f, m_time);
    if (scene.GetWatershed()) solver.opacity *= 1.0f-glm::smoothstep(f.impact, f.flow, m_time);
}

void Cinematic::FrameCamera(Camera& camera, float aspect) const {
    if (!Active() || !followCamera) return;
    auto path = MakePath(m_film);
    int i = Segment(path,m_time);
    // Cubic Hermite interpolation keeps angular speed continuous across cuts.
    auto velocity = [&](int k) {
        if (k == 0 || k == 6) return glm::vec4(0);
        return (path[k+1].orbit-path[k-1].orbit)/(path[k+1].second-path[k-1].second);
    };
    float span = path[i+1].second-path[i].second;
    float t = (m_time-path[i].second)/span;
    auto pose = glm::mix(path[i].orbit,path[i+1].orbit,t*t*(3-2*t))
              + span*t*(1-t)*((1-t)*velocity(i)-t*velocity(i+1));
    float fit = (m_film == Film::Flood ? 1.0f : 1.28f) / std::max(.25f,aspect);
    camera.SetOrbit(pose.x,pose.y,pose.z*m_scale*std::max(1.0f,fit),pose.w*m_scale);
}
