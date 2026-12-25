#include "geometry/Watershed.h"
#include <glad/glad.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <numeric>
#include <queue>

namespace {
constexpr int width = 4096, height = width / 2;
constexpr float pi = 3.14159265f;

// Stamp a soft-edged channel into a longitude/latitude mask. Wrap at the
// meridian and compensate for the shrinking distance between longitudes.
void Stamp(std::vector<unsigned char>& pixels, glm::vec3 direction, float radius) {
    direction = glm::normalize(direction);
    float x = (std::atan2(direction.z,direction.x) / (2*pi) + .5f) * width - .5f;
    float y = (std::asin(glm::clamp(direction.y,-1.f,1.f)) / pi + .5f) * height - .5f;
    float scale = std::max(.025f, std::sqrt(std::max(0.f,1-direction.y*direction.y)));
    int dx = int(std::ceil((radius+1)/scale)), dy = int(std::ceil(radius+1));
    for (int j = std::max(0,int(y)-dy); j <= std::min(height-1,int(y)+dy); ++j) {
        for (int i = int(x)-dx; i <= int(x)+dx; ++i) {
            float a = (i-x)*scale, b = j-y;
            float alpha = std::clamp(radius+.5f-std::sqrt(a*a+b*b),0.f,1.f);
            auto& pixel = pixels[j*width+(i+width)%width];
            pixel = std::max(pixel, static_cast<unsigned char>(255*alpha));
        }
    }
}
}

Watershed::Watershed(const Icosahedron& terrain) {
    const auto& vertices = terrain.GetVertices();
    const auto& faces = terrain.GetIndices();
    const auto n = static_cast<unsigned>(vertices.size());
    std::vector<glm::vec3> dirs(n);
    std::vector<float> elevation(n), area(n);
    std::vector<std::vector<unsigned>> neighbors(n);
    std::vector<unsigned> order(n);
    std::iota(order.begin(),order.end(),0u);
    for (unsigned i=0; i<n; ++i) {
        dirs[i] = glm::normalize(vertices[i]);
        elevation[i] = terrain.Elevation(i);
    }
    // One directed edge per face side. Adjacent triangles supply the reverse.
    for (size_t j=0; j<faces.size(); j+=3) {
        unsigned a=faces[j], b=faces[j+1], c=faces[j+2];
        neighbors[a].push_back(b);
        neighbors[b].push_back(c);
        neighbors[c].push_back(a);
        float share = glm::length(glm::cross(dirs[b]-dirs[a],dirs[c]-dirs[a])) / 6.f;
        area[a]+=share;
        area[b]+=share;
        area[c]+=share;
    }
    std::sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return elevation[a]<elevation[b];});
    const double oceanArea = .665 * std::accumulate(area.begin(),area.end(),0.0);
    double volume = 0, submerged = 0;
    float previous = elevation[order.front()];
    for (auto i : order) {
        volume += (elevation[i]-previous)*submerged;
        submerged += area[i];
        m_contours.push_back({volume,submerged,elevation[i]});
        previous = elevation[i];
        if (submerged >= oceanArea) break;
    }
    m_coast = m_contours.back().height;
    Fill(0);

    // Priority flood from all ocean outlets. Interior depressions drain at
    // their lowest spill point. Every downstream link leads to an earlier
    // vertex in the visitation order, including across flat basins.
    using Entry = std::pair<float,unsigned>;
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
    std::vector<unsigned> downstream(n,n);
    for (unsigned i=0; i<n; ++i) {
        if (elevation[i] > m_coast) continue;
        downstream[i] = i;
        queue.emplace(elevation[i],i);
    }
    order.clear();
    while (!queue.empty()) {
        auto [level,i] = queue.top();
        queue.pop();
        order.push_back(i);
        for (auto next : neighbors[i]) {
            if (downstream[next] != n) continue;
            downstream[next] = i;
            queue.emplace(std::max(level,elevation[next]),next);
        }
    }

    // Route a curve through each junction, tangent to the largest incoming
    // tributary. Smaller streams join that same curve at the shared vertex.
    std::vector<unsigned> upstream(n,n);
    for (auto it=order.rbegin(); it!=order.rend(); ++it) {
        unsigned i=*it, next=downstream[i];
        if (i==next) continue;
        area[next] += area[i];
        if (upstream[next]==n || area[i]>area[upstream[next]]) upstream[next]=i;
    }
    std::vector<unsigned char> pixels(width*height);
    constexpr float threshold = .0045f;
    for (unsigned i : order) {
        unsigned next=downstream[i];
        if (i==next || area[i]<threshold) continue;
        ++m_channels;
        float radius = std::clamp(.64f*std::sqrt(area[i]/threshold),.64f,1.95f);
        glm::vec3 a = dirs[i], b = dirs[next];
        glm::vec3 prev = upstream[i]==n ? a : dirs[upstream[i]];
        glm::vec3 after = dirs[downstream[next]];
        int samples = 2 + int(glm::length(a-b)*width/pi);
        bool head = upstream[i]==n || area[upstream[i]]<threshold;
        for (int k=0; k<=samples; ++k) {
            float t = float(k)/samples;
            auto curve = glm::mix(a,b,t*t*(3-2*t))
                       + .5f*t*(1-t)*((1-t)*(b-prev)-t*(after-a));
            Stamp(pixels,curve,radius*(head ? t : 1.0f));
        }
    }
    glGenTextures(1,&m_rivers);
    glBindTexture(GL_TEXTURE_2D,m_rivers);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,width,height,0,GL_RED,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
}

Watershed::~Watershed() {
    glDeleteTextures(1,&m_rivers);
}

void Watershed::Fill(float fraction) {
    m_fraction = std::clamp(fraction,0.f,1.f);
    double volume = m_contours.back().volume * m_fraction;
    auto it = std::upper_bound(m_contours.begin(),m_contours.end(),volume,
        [](double v,const Contour& c){ return v < c.volume; });
    const auto& base = *std::prev(it);
    m_level = base.height + float((volume-base.volume)/base.area);
}
