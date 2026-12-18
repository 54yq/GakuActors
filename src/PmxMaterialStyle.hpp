#pragma once

#include <array>
#include <string_view>

namespace GakuActors::pmx_material_style {

// A single sRGB pixel (188, 0, 0, 0). Shader sampling yields a neutral
// diffuse bias of about 0.5 and zero smoothness, metalness and reflectance.
inline constexpr std::array<unsigned char, 70> NeutralDefPng{
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
    0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
    0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41, 0x54, 0x78,
    0x9C, 0x63, 0xD8, 0xC3, 0xC0, 0xC0, 0x00, 0x00, 0x02, 0xF5, 0x00, 0xBD, 0xD5, 0x02,
    0x40, 0xBA, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

struct Result {
    bool shadeMap{};
    bool neutralDefinition{};
    bool cullOverride{};
};

// Callbacks confirm the property and operate on the preview's own clone.
template<class SetTexture, class SetFloat, class SetColor>
Result ApplyCampusBody(std::string_view shaderName, void* authoredDiffuse, void* neutralDef,
    bool doubleSided, SetTexture&& setTexture, SetFloat&& setFloat, SetColor&& setColor) {
    Result result;
    if (shaderName != "Campus/Actor/Default" || !authoredDiffuse) return result;

    // Use the same UV-aligned authored palette in both halves of the native
    // ramp blend. The carrier's ramp remains the light-response lookup.
    result.shadeMap = setTexture("_ShadeMap", authoredDiffuse);
    result.neutralDefinition = neutralDef && setTexture("_DefMap", neutralDef);
    setColor("_ShadeMultiplyColor", std::array{0.75f, 0.79f, 0.86f, 1.0f});

    // Carrier overlays and accessory ramps refer to materials on its mesh.
    setFloat("_LayerWeight", 0.0f);
    setColor("_RampAddColor", std::array{0.0f, 0.0f, 0.0f, 0.0f});
    if (doubleSided) result.cullOverride = setFloat("_Cull", 0.0f);
    return result;
}

}
