#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace GakuActors::EyeVisibility {
struct Sheet {
    bool valid{};
    std::size_t flipped{};
    std::vector<int> indices; // Empty when the original winding already works.
};

// Only call for independent eye sheets, after the rig is aligned to +Z.
// Some sclera bowls have inward-facing rims even with valid author normals.
// Use the projected area of each triangle, not those shading normals. This
// lets the GPU cull against the actual view (including a mirror) without
// disabling a whole renderer based on the main camera.
inline Sheet orient(const std::vector<std::array<float,3>>& positions,
                    const std::vector<int>& triangles){
    Sheet result;
    if(triangles.size()%3)return {};
    for(std::size_t t=0;t<triangles.size();t+=3){
        for(unsigned j=0;j<3;++j)
            if(static_cast<std::size_t>(triangles[t+j])>=positions.size())return {};
        const auto& a=positions[triangles[t]];
        const auto& b=positions[triangles[t+1]];
        const auto& c=positions[triangles[t+2]];
        const double area=(double(b[0])-a[0])*(double(c[1])-a[1])-
                          (double(b[1])-a[1])*(double(c[0])-a[0]);
        if(!std::isfinite(area))return {};
        if(area==0)continue;
        result.valid=true;
        if(area>0)continue;
        if(result.indices.empty())result.indices=triangles;
        std::swap(result.indices[t+1],result.indices[t+2]);
        ++result.flipped;
    }
    return result;
}
}
