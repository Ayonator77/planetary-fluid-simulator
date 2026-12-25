#pragma once
#include "geometry/Icosahedron.h"
#include <vector>

// Drainage for the Living Planet shot. Elevations are relative to unit radius.
class Watershed {
public:
    explicit Watershed(const Icosahedron& terrain);
    ~Watershed();
    Watershed(const Watershed&) = delete;
    Watershed& operator=(const Watershed&) = delete;

    void Fill(float fraction);
    float Level() const { return m_level; }
    float Coast() const { return m_coast; }
    float Fraction() const { return m_fraction; }
    unsigned RiverMap() const { return m_rivers; }
    unsigned ChannelCount() const { return m_channels; }

private:
    // Cumulative volume and submerged area at each successive contour.
    struct Contour { double volume, area; float height; };
    std::vector<Contour> m_contours;
    float m_level = 0, m_coast = 0, m_fraction = 0;
    unsigned m_rivers = 0, m_channels = 0;
};
