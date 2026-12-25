#include "physics/SphSolver.h"
#include <glad/glad.h>
#include <cmath>
#include <bit>
#include <algorithm>
#include <iostream>
#include <fstream>

SphSolver::SphSolver(const SphParams& params) : m_params(params) {
    m_compute_spatial_hash = std::make_unique<ComputeShader>("assets/shaders/sph_hash.comp");
    m_compute_bitonic_sort = std::make_unique<ComputeShader>("assets/shaders/sph_sort.comp");
    m_compute_spatial_offsets = std::make_unique<ComputeShader>("assets/shaders/sph_offsets.comp");
    m_compute_density_pressure = std::make_unique<ComputeShader>("assets/shaders/sph_density.comp");
    m_compute_forces = std::make_unique<ComputeShader>("assets/shaders/sph_forces.comp");
}

SphSolver::~SphSolver() {
    if (m_VAO) glDeleteVertexArrays(1, &m_VAO);
    if (m_SSBO) glDeleteBuffers(1, &m_SSBO);
    if (m_spatial_indicesSSBO) glDeleteBuffers(1, &m_spatial_indicesSSBO);
    if (m_spatial_offsetSSBO) glDeleteBuffers(1, &m_spatial_offsetSSBO);
}

void SphSolver::Reset(const PlanetParams& planet) {
    interpolation = opacity = 1.0f;
    InitializeParticles(planet);
    SetupBuffers();
    m_isSpawned = true;
}

void SphSolver::InitializeParticles(const PlanetParams& planet) {
    const int count = std::clamp(m_params.spawn_count, 1000, 60000);
    m_particles.assign(count, Particle{});
    const float base = 1.0f + std::max(planet.sea_level, 2.4f * planet.amplitude);
    if (m_params.shape == WaterShape::Rain) {
        // A Fibonacci sphere gives every latitude the same water per unit area.
        // Stagger the fall heights to spread impacts out over time.
        constexpr double goldenAngle = 2.399963229728653;
        for (int i = 0; i < count; ++i) {
            const float y = 1.0f - 2.0f * (i + .5f) / count;
            const float r = std::sqrt(1.0f - y*y);
            const double angle = goldenAngle * i;
            const glm::vec3 direction(r * std::cos(angle), y, r * std::sin(angle));
            const float height = .12f + .62f * ((i * 1779033703u) >> 8) / 16777216.0f;
            m_particles[i].position = glm::vec4(direction * (base + height), 0);
        }
    } else if (m_params.shape == WaterShape::Block) {
        const int side = static_cast<int>(std::ceil(std::cbrt(count)));
        const float spacing = m_params.smoothing_radius * .5f;
        const float offset = (side - 1) * spacing * .5f;
        for (int i = 0; i < count; ++i) {
            const int x = i % side, z = (i / side) % side, y = i / (side*side);
            // The dense block is connected even when dropped while paused.
            m_particles[i].position = {x*spacing-offset, 3.0f+y*spacing, z*spacing-offset,
                                       1.0f / (spacing * spacing * spacing)};
        }
    } else {
        InitializeFormation(base);
    }
    for (auto& p : m_particles) p.force = glm::vec4(glm::vec3(p.position), p.force.w);
    m_params.active_particle_count = count;
}

void SphSolver::InitializeFormation(float terrainRadius) {
    constexpr float pi = 3.14159265f;
    const int count = static_cast<int>(m_particles.size());
    const float spacing = std::clamp(m_params.smoothing_radius * .56f, .018f, .045f);
    const float density = 1.0f / (spacing * spacing * spacing);
    if (m_params.shape == WaterShape::Ring) {
        // Sweep a filled disk around a tilted axis. Give each sample the
        // tangential velocity of a rotating torus before gravity takes over.
        const float major = terrainRadius + .86f;
        const float minor = std::sqrt(count * spacing * spacing * spacing /
                                                       (2.0f * pi * pi * major));
        const int slices = std::max(1, int(2.0f * pi * major / spacing));
        constexpr float tilt = pi / 12.0f;
        const glm::vec3 axisX(std::cos(tilt), std::sin(tilt), 0), axisZ(0, 0, 1);
        const glm::vec3 normal(-axisX.y, axisX.x, 0);
        for (int i=0; i<count; ++i) {
            const int slice = i % slices, layer = i / slices;
            const int layers = 1 + (count - 1 - slice) / slices;
            const float angle = 2.0f * pi * (slice + .5f * (layer % 2)) / slices;
            const float phase = layer * 2.39996323f;
            const float offset = minor * std::sqrt((layer + .5f) / layers);
            const float r = major + offset * std::cos(phase);
            const glm::vec3 radial = axisX*std::cos(angle) + axisZ*std::sin(angle);
            const glm::vec3 tangent = axisZ*std::cos(angle) - axisX*std::sin(angle);
            m_particles[i].position = glm::vec4(radial*r + normal*(offset*std::sin(phase)), density);
            m_particles[i].velocity = glm::vec4(tangent * (r * 2.05f), 0);
        }
        return;
    }

    // Fill a ball from the inside out using concentric equal-area shells.
    // Interleaving mirrored pairs preserves symmetry for the two impacts.
    const bool paired = m_params.shape == WaterShape::Opposing;
    const int perBall = paired ? (count+1)/2 : count;
    const float radius = spacing * std::cbrt(3.0f * perBall / (4.0f*pi));
    const glm::vec3 center = (paired ? glm::vec3(1,0,0) : glm::vec3(0,1,0))
                             * (terrainRadius + radius + .92f);
    const int shells = std::max(1, int(std::round(radius/spacing)));
    int start = 0;
    for (int shell = 1; shell <= shells; ++shell) {
        const float fraction = float(shell)/shells;
        const int end = int(std::round(perBall * fraction * fraction * fraction));
        const float r = radius * (shell-.5f) / shells;
        for (int i = start; i < end; ++i) {
            const float y = 1.0f - 2.0f * (i-start+.5f)/(end-start);
            const float horizontal = std::sqrt(1.0f-y*y);
            const double angle = i * 2.399963229728653;
            glm::vec3 dir(horizontal*std::cos(angle), y, horizontal*std::sin(angle));
            const glm::vec3 pos = center + dir*r;
            const int index = paired ? 2*i : i;
            m_particles[index].position = glm::vec4(pos, density);
            if (paired && index+1 < count) m_particles[index+1].position = glm::vec4(-pos, density);
        }
        start = end;
    }
}

void SphSolver::SetupBuffers() {
// 1. Generate all buffers
    if (m_VAO == 0) glGenVertexArrays(1, &m_VAO);
    if (m_SSBO == 0) glGenBuffers(1, &m_SSBO);
    if (m_spatial_indicesSSBO == 0) glGenBuffers(1, &m_spatial_indicesSSBO); 
    if (m_spatial_offsetSSBO == 0) glGenBuffers(1, &m_spatial_offsetSSBO);

    glBindVertexArray(m_VAO);

    // 2. The Main Particle Buffer (Binding 0)
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, m_particles.size() * sizeof(Particle), m_particles.data(), GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_SSBO);

    // 3. The Spatial Indices Buffer (Binding 1)
    // Needs to hold a uvec2 (8 bytes) for every particle: [Hash, OriginalIndex]
    unsigned int sort_capacity = 65536; 
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_spatial_indicesSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sort_capacity * sizeof(unsigned int) * 2, nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_spatial_indicesSSBO);

    // 4. The Spatial Offsets Buffer (Binding 2)
    // Needs to hold one uint (4 bytes) for every grid cell in the universe
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_spatial_offsetSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, m_params.spatial_grid_size * sizeof(unsigned int), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_spatial_offsetSSBO);

    // 5. Setup the VAO for the Renderer
    glBindBuffer(GL_ARRAY_BUFFER, m_SSBO);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Particle), (void*)offsetof(Particle, position));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Particle), (void*)offsetof(Particle, force));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Particle), (void*)offsetof(Particle, velocity));
    glEnableVertexAttribArray(2);

    glBindVertexArray(0);

}

void SphSolver::Update(float dt, const PlanetParams& planetParams) {
    if (!m_isSpawned) return;

    if (dt > 0.016f) dt = 0.016f; 

    // Keep individual steps within 8 ms. The cinematic clock feeds one
    // fixed step per call and interpolates between the two particle states.
    const int SUB_STEPS = dt <= .008f ? 1 : 2;
    float sub_dt = dt / static_cast<float>(SUB_STEPS);
    // Sort only the occupied power-of-two prefix of the allocated buffer.
    const auto sort_capacity = std::bit_ceil(static_cast<unsigned int>(m_params.active_particle_count));
    const unsigned int hash_groups = (sort_capacity + 255) / 256;
    // Rebuild the spatial index after each integration. Fast particles can cross
    // an entire cell per substep, leaving even their own density sample behind.
    for (int step = 0; step < SUB_STEPS; step++) {
        // PASS 0 - SPATIAL HASHING & SORTING
        // 0A: Hash Pass
        m_compute_spatial_hash->Bind();
        m_compute_spatial_hash->SetInt("u_numParticles", m_params.active_particle_count);
        m_compute_spatial_hash->SetFloat("u_smoothingRadius", m_params.smoothing_radius);
        m_compute_spatial_hash->SetInt("u_tableSize", m_params.spatial_grid_size);
        m_compute_spatial_hash->Dispatch(hash_groups, 1, 1);
        m_compute_spatial_hash->Wait();

        // 0B: Bitonic Sort Pass
        m_compute_bitonic_sort->Bind();
        m_compute_bitonic_sort->SetInt("u_numElements", sort_capacity);

        // The recursive CPU dispatch loop required to execute a Bitonic Sort on the GPU
        for (unsigned int k = 2; k <= sort_capacity; k <<= 1) {
            for (unsigned int j = k >> 1; j > 0; j >>= 1) {
                m_compute_bitonic_sort->SetInt("u_k", k);
                m_compute_bitonic_sort->SetInt("u_j", j);
                m_compute_bitonic_sort->Dispatch(hash_groups, 1, 1);
                m_compute_bitonic_sort->Wait();
            }
        }

        // 0C: Clear the Offsets Buffer
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_spatial_offsetSSBO);
        unsigned int clearVal = 0xFFFFFFFF; // 0xFFFFFFFF means "Empty Cell"
        glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &clearVal);

        unsigned int num_groups = (m_params.active_particle_count + 255) / 256;

        // 0D: Offset Pass
        m_compute_spatial_offsets->Bind();
        m_compute_spatial_offsets->SetInt("u_numParticles", m_params.active_particle_count);
        m_compute_spatial_offsets->Dispatch(num_groups, 1, 1);
        m_compute_spatial_offsets->Wait();


        // ----- PASS 1: Density & Pressure -----
        m_compute_density_pressure->Bind();
        m_compute_density_pressure->SetInt("u_tableSize", m_params.spatial_grid_size);
        m_compute_density_pressure->SetInt("u_numParticles", m_params.active_particle_count);
        m_compute_density_pressure->SetFloat("u_smoothingRadius", m_params.smoothing_radius);
        m_compute_density_pressure->SetFloat("u_targetDensity", m_params.target_density);
        m_compute_density_pressure->SetFloat("u_pressureMultiplier", m_params.pressure_multiplier);

        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_SSBO);
        m_compute_density_pressure->Dispatch(num_groups, 1, 1);
        m_compute_density_pressure->Wait();

        // ----- PASS 2: Forces & Integration -----
        m_compute_forces->Bind();
        m_compute_forces->SetInt("u_tableSize", m_params.spatial_grid_size);
        m_compute_forces->SetInt("u_numParticles", m_params.active_particle_count);
        m_compute_forces->SetFloat("u_smoothingRadius", m_params.smoothing_radius);
        m_compute_forces->SetFloat("u_viscosity", m_params.viscosity);
        m_compute_forces->SetFloat("u_gravity", m_params.gravity);
        m_compute_forces->SetFloat("u_collisionDamping", m_params.collision_damping);
        m_compute_forces->SetFloat("u_dt", sub_dt); // Pass the micro-dt!

        // ---- PASS 3: Planet Parameters ----
        m_compute_forces->SetFloat("u_planetAmplitude", planetParams.amplitude);
        m_compute_forces->SetFloat("u_planetFrequency", planetParams.frequency);
        m_compute_forces->SetInt("u_planetOctaves", planetParams.octaves);
        m_compute_forces->SetFloat("u_planetSeaLevel", planetParams.sea_level);
        m_compute_forces->SetInt("u_planetSeed", planetParams.seed);

        // All neighbor reads must finish before any thread moves its particle.
        m_compute_forces->SetInt("u_integrate", 0);
        m_compute_forces->Dispatch(num_groups, 1, 1);
        m_compute_forces->Wait();
        m_compute_forces->SetInt("u_integrate", 1);
        m_compute_forces->Dispatch(num_groups, 1, 1);
        m_compute_forces->Wait();
    }

    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    if (m_logFramesRemaining > 0) {
        WriteLogFrame();
    }
}

void SphSolver::WriteLogFrame() {
    // If this is the first frame of the capture, open the file and write the parameters
    if (m_logFramesRemaining == 5) {
        m_logFile.open("gpu_vram_multiframe_dump.txt");
        m_logFile << "=== SPH MULTI-FRAME DIAGNOSTIC ===\n";
        m_logFile << "Active Particles:    " << m_params.active_particle_count << "\n";
        m_logFile << "Smoothing Radius:    " << m_params.smoothing_radius << " (Sphere of Influence)\n";
        m_logFile << "Target Density:      " << m_params.target_density << "\n";
        m_logFile << "Pressure Multiplier: " << m_params.pressure_multiplier << "\n";
        m_logFile << "==================================\n\n";
        std::cout << "[LOGGING] Starting 5-frame capture..." << std::endl;
    }

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
    Particle* ptr = (Particle*)glMapBuffer(GL_SHADER_STORAGE_BUFFER, GL_READ_ONLY);
    
    if (ptr) {
        float maxVel = 0.0f;
        float minDensity = 999999.0f;
        float maxDensity = -999999.0f;
        
        for (int i = 0; i < m_params.active_particle_count; i++) {
            float v = glm::length(glm::vec3(ptr[i].velocity));
            maxVel = std::max(maxVel, v);
            
            float d = ptr[i].position.w;
            if (!std::isnan(d)) {
                minDensity = std::min(minDensity, d);
                maxDensity = std::max(maxDensity, d);
            }
        }

        m_logFile << "--- FRAME " << (6 - m_logFramesRemaining) << " ---\n";
        m_logFile << "Max Velocity: " << maxVel << " m/s\n";
        m_logFile << "Density Range: [" << minDensity << ", " << maxDensity << "]\n";
        
        // Dump a sample set of particles to track their specific movement across frames
        for (int i = 0; i < 15; i++) {
            m_logFile << "[" << i << "] "
                      << "P(" << ptr[i].position.x << ", " << ptr[i].position.y << ", " << ptr[i].position.z << ") | "
                      << "D:" << ptr[i].position.w << " | "
                      << "Pr:" << ptr[i].velocity.w << "\n";
        }
        m_logFile << "\n";
        
        glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Decrement the counter
    m_logFramesRemaining--;
    
    // Close the file if the capture is complete
    if (m_logFramesRemaining <= 0) {
        m_logFile.close();
        std::cout << "[LOGGING] Multi-frame capture complete! Saved to gpu_vram_multiframe_dump.txt" << std::endl;
    }
}

void SphSolver::ExportHydrostaticCSV() {
    if (!m_isSpawned || m_params.active_particle_count == 0) {
        std::cerr << "[WARNING] Cannot export CSV. Simulation has not been started." << std::endl;
        return;
    }

    std::cout << "[V&V] Mapping VRAM to CPU..." << std::endl;
    
    // Lock the GPU buffer for reading
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
    Particle* ptr = (Particle*)glMapBuffer(GL_SHADER_STORAGE_BUFFER, GL_READ_ONLY);

    if (ptr) {
        std::ofstream csvFile("hydrostatic_profile.csv");
        
        // Write standard CSV headers
        csvFile << "RadiusFromCore,Density,Pressure,VelocityMagnitude\n";

        for (int i = 0; i < m_params.active_particle_count; i++) {
            // Reconstruct the physics profile
            float radius = glm::length(glm::vec3(ptr[i].position));
            float density = ptr[i].position.w;
            float pressure = ptr[i].velocity.w;
            float velocityMag = glm::length(glm::vec3(ptr[i].velocity));

            // Discard completely dead/nan particles to keep the dataset clean
            if (!std::isnan(density)) {
                csvFile << radius << "," << density << "," << pressure << "," << velocityMag << "\n";
            }
        }

        csvFile.close();
        glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
        std::cout << "[V&V] Successfully exported " << m_params.active_particle_count 
                  << " particles to 'hydrostatic_profile.csv'." << std::endl;
    } else {
        std::cerr << "[FATAL] Failed to map GPU buffer for CSV export!" << std::endl;
    }
    
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}