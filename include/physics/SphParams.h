#pragma once

enum class WaterShape { Rain, Block, Sphere, Ring, Opposing };

struct SphParams {
    WaterShape shape = WaterShape::Rain;
    int spawn_count = 32768;
    int active_particle_count = 0;

    //total numvber of spatial grid cells, 2^18 (must be a power of 2 for bitonic sort to work)
    int spatial_grid_size = 262144;
    float smoothing_radius = 0.061f;
    float target_density = 2000.0f; // water is roughly 1000 kg/m^3
    float pressure_multiplier = 0.50f;
    float viscosity = 0.05f;
    float gravity = -9.81f;
    float collision_damping = 0.18f;
};