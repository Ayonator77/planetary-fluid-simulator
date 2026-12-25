#pragma once
#include <cstdint>

/**
 * Plain data struct to hold planet generation parameters
 * Scene owns the applied values shared by the mesh, shading and SPH solver.
 */
struct PlanetParams{
    bool operator==(const PlanetParams&) const = default;
    uint32_t seed  = 42;
    int subdivisions = 6;
    float amplitude = 0.078f;
    float frequency = 1.26f;
    int octaves = 6;
    float sea_level = 0.054f;
};