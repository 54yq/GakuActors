#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace GakuActors::pmx_preview {

struct Position {
    float x, y, z;
};
static_assert(sizeof(Position) == 3 * sizeof(float));

struct PreviewUv {
    float u, v;
};
static_assert(sizeof(PreviewUv) == 2 * sizeof(float));

struct PreviewMaterial {
    enum Flag : uint32_t { DoubleSided = 1, TextureAlpha = 2 };
    uint32_t indexCount;
    int32_t textureIndex;
    std::array<float, 4> diffuse;
    uint32_t flags;
};
static_assert(sizeof(PreviewMaterial) == 28);

struct PreviewTexture {
    uint32_t width{}, height{};
    std::vector<uint8_t> encoded;

    bool ReadExtent() {
        const auto& bytes = encoded;
        constexpr std::array<uint8_t, 8> pngSignature{137, 80, 78, 71, 13, 10, 26, 10};
        if (bytes.size() >= 33 && std::equal(pngSignature.begin(), pngSignature.end(), bytes.begin()) &&
            bytes[8] == 0 && bytes[9] == 0 && bytes[10] == 0 && bytes[11] == 13 &&
            bytes[12] == 'I' && bytes[13] == 'H' && bytes[14] == 'D' && bytes[15] == 'R') {
            const auto be32 = [&](size_t offset) {
                return (uint32_t{bytes[offset]} << 24) | (uint32_t{bytes[offset + 1]} << 16) |
                    (uint32_t{bytes[offset + 2]} << 8) | bytes[offset + 3];
            };
            width = be32(16);
            height = be32(20);
            return width && height;
        }
        if (bytes.size() < 4 || bytes[0] != 0xff || bytes[1] != 0xd8) return false;
        const auto be16 = [&](size_t offset) { return (uint32_t{bytes[offset]} << 8) | bytes[offset + 1]; };
        for (size_t at = 2; at + 4 <= bytes.size();) {
            if (bytes[at++] != 0xff) return false;
            while (at < bytes.size() && bytes[at] == 0xff) ++at;
            if (at + 3 > bytes.size()) return false;
            const auto marker = bytes[at++];
            if (marker == 0xd9 || marker == 0xda) return false;
            const auto length = be16(at);
            if (length < 2 || length > bytes.size() - at) return false;
            if (marker == 0xc0 || marker == 0xc1 || marker == 0xc2) {
                if (length < 8) return false;
                height = be16(at + 3);
                width = be16(at + 5);
                return width && height;
            }
            at += length;
        }
        return false;
    }
};

struct PreviewSampleTime {
    uint32_t first, second;
    float alpha;
};

struct PreviewStream {
    static constexpr uint32_t FramesPerSecond = 30;
    static constexpr uint32_t MaxVertices = 262144;
    uint32_t vertexCount{};
    uint32_t frameCount{};
    std::vector<int32_t> triangles;
    std::vector<Position> positions;
    std::vector<PreviewUv> uvs;
    std::vector<uint32_t> animatedUvIndices;
    std::vector<PreviewUv> animatedUvValues;
    std::vector<PreviewMaterial> materials;
    std::vector<PreviewTexture> textures;

    bool HasMaterials() const noexcept { return !materials.empty(); }

    Position At(uint32_t frame, uint32_t vertex) const noexcept {
        return positions[static_cast<size_t>(frame) * vertexCount + vertex];
    }

    PreviewSampleTime TimeAt(double elapsed) const noexcept {
        if (frameCount < 2 || !std::isfinite(elapsed) || elapsed < 0.0) return {0, 0, 0.0f};
        const double phase = std::fmod(elapsed * FramesPerSecond, frameCount);
        const auto first = static_cast<uint32_t>(phase);
        const auto second = first + 1 < frameCount ? first + 1 : first;
        return {first, second, static_cast<float>(phase - first)};
    }

    PreviewSampleTime FrameToTime(uint32_t frame) const noexcept {
        if (!frameCount) return {0, 0, 0.0f};
        const auto clamped = (std::min)(frame, frameCount - 1);
        return {clamped, clamped, 0.0f};
    }

    PreviewUv SampleAnimatedUv(PreviewSampleTime time, size_t channel) const noexcept {
        const size_t count = animatedUvIndices.size();
        const auto a = animatedUvValues[time.first * count + channel];
        const auto b = animatedUvValues[time.second * count + channel];
        return {std::lerp(a.u, b.u, time.alpha), std::lerp(a.v, b.v, time.alpha)};
    }

    void Sample(double elapsed, Position* out) const noexcept { Sample(TimeAt(elapsed), out); }

    void Sample(PreviewSampleTime time, Position* out) const noexcept {
        const auto [first, second, alpha] = time;
        for (uint32_t i = 0; i < vertexCount; ++i) {
            const Position a = At(first, i), b = At(second, i);
            out[i] = {std::lerp(a.x, b.x, alpha), std::lerp(a.y, b.y, alpha), std::lerp(a.z, b.z, alpha)};
        }
    }

    bool Read(const std::filesystem::path& path, std::string& error) {
        static_assert(std::endian::native == std::endian::little);
        constexpr uint64_t maxBytes = 96ull * 1024 * 1024;
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) {
            error = "preview file could not be opened";
            return false;
        }
        const auto bytes = input.tellg();
        input.seekg(0);
        std::array<char, 8> magic{};
        std::array<uint32_t, 4> header{};
        input.read(magic.data(), magic.size());
        input.read(reinterpret_cast<char*>(header.data()), sizeof(header));
        constexpr std::array basic{'A', 'R', 'P', 'M', 'X', '0', '0', '1'};
        constexpr std::array textured{'A', 'R', 'P', 'M', 'X', '0', '0', '2'};
        constexpr std::array animated{'A', 'R', 'P', 'M', 'X', '0', '0', '3'};
        if (!input || (magic != basic && magic != textured && magic != animated)) {
            error = "preview header is invalid";
            return false;
        }
        const auto [vertices, indices, frames, fps] = header;
        const uint64_t samples = static_cast<uint64_t>(vertices) * frames;
        std::array<uint32_t, 2> appearance{};
        const bool hasAppearance = magic != basic;
        if (hasAppearance) input.read(reinterpret_cast<char*>(appearance.data()), sizeof(appearance));
        const auto [materialCount, textureCount] = appearance;
        constexpr uint32_t maxMaterials = 512, maxTextures = 256;
        if (!input || (hasAppearance && (!materialCount || materialCount > maxMaterials || textureCount > maxTextures))) {
            error = "preview material or texture count is invalid";
            return false;
        }
        const uint64_t geometry = sizeof(magic) + sizeof(header) + static_cast<uint64_t>(indices) * sizeof(int32_t) +
            samples * sizeof(Position);
        const uint64_t minimumBytes = hasAppearance ? geometry + sizeof(appearance) +
            static_cast<uint64_t>(vertices) * sizeof(PreviewUv) +
            static_cast<uint64_t>(materialCount) * sizeof(PreviewMaterial) +
            static_cast<uint64_t>(textureCount) * sizeof(uint32_t) : geometry;
        if (vertices < 3 || vertices > MaxVertices || indices < 3 || indices % 3 ||
            frames < 2 || fps != FramesPerSecond || bytes < 0 || minimumBytes > maxBytes ||
            bytes > static_cast<std::streamoff>(maxBytes) || bytes < static_cast<std::streamoff>(minimumBytes) ||
            (magic == basic && bytes != static_cast<std::streamoff>(minimumBytes))) {
            error = "preview dimensions or byte count are invalid";
            return false;
        }

        PreviewStream candidate;
        candidate.vertexCount = vertices;
        candidate.frameCount = frames;
        candidate.triangles.resize(indices);
        candidate.positions.resize(static_cast<size_t>(samples));
        input.read(reinterpret_cast<char*>(candidate.triangles.data()),
            static_cast<std::streamsize>(indices) * sizeof(int32_t));
        input.read(reinterpret_cast<char*>(candidate.positions.data()),
            static_cast<std::streamsize>(samples) * sizeof(Position));
        if (!input) {
            error = "preview file changed while it was being read";
            return false;
        }
        for (const int32_t index : candidate.triangles) {
            if (index >= 0 && static_cast<uint32_t>(index) < vertices) continue;
            error = "preview triangle index is out of range";
            return false;
        }
        for (const Position position : candidate.positions) {
            const auto valid = [](float value) { return std::isfinite(value) && std::abs(value) <= 1000.0f; };
            if (valid(position.x) && valid(position.y) && valid(position.z)) continue;
            error = "preview vertex coordinate is invalid";
            return false;
        }
        if (hasAppearance && !candidate.ReadAppearance(input, bytes, materialCount, textureCount, error)) return false;
        if (magic == animated && !candidate.ReadAnimatedUvs(input, bytes, error)) return false;
        if (input.tellg() != bytes) {
            error = "preview has trailing appearance bytes";
            return false;
        }
        *this = std::move(candidate);
        return true;
    }

private:
    bool ReadAppearance(std::ifstream& input, std::streamoff fileBytes, uint32_t materialCount,
        uint32_t textureCount, std::string& error) {
        uvs.resize(vertexCount);
        materials.resize(materialCount);
        input.read(reinterpret_cast<char*>(uvs.data()), static_cast<std::streamsize>(uvs.size() * sizeof(PreviewUv)));
        input.read(reinterpret_cast<char*>(materials.data()), static_cast<std::streamsize>(materials.size() * sizeof(PreviewMaterial)));
        if (!input) {
            error = "preview appearance data is truncated";
            return false;
        }
        for (const auto& uv : uvs) {
            if (std::isfinite(uv.u) && std::isfinite(uv.v)) continue;
            error = "preview UV coordinate is invalid";
            return false;
        }
        uint64_t covered = 0;
        for (const auto& material : materials) {
            const auto valid = [](float value) { return std::isfinite(value); };
            if (!material.indexCount || material.indexCount % 3 || material.textureIndex < -1 ||
                material.textureIndex >= static_cast<int32_t>(textureCount) ||
                (material.flags & ~(PreviewMaterial::DoubleSided | PreviewMaterial::TextureAlpha)) ||
                !std::all_of(material.diffuse.begin(), material.diffuse.end(), valid)) {
                error = "preview material description is invalid";
                return false;
            }
            covered += material.indexCount;
        }
        if (covered != triangles.size()) {
            error = "preview material groups do not cover the triangles";
            return false;
        }
        constexpr uint32_t maxTextureExtent = 8192;
        constexpr uint64_t pixelBudget = 96ull * 1024 * 1024;
        uint64_t pixels = 0;
        textures.resize(textureCount);
        for (auto& texture : textures) {
            uint32_t length = 0;
            input.read(reinterpret_cast<char*>(&length), sizeof(length));
            const auto offset = input.tellg();
            if (!input || !length || offset < 0 || static_cast<std::streamoff>(length) > fileBytes - offset) {
                error = "preview texture bytes are truncated";
                return false;
            }
            texture.encoded.resize(length);
            input.read(reinterpret_cast<char*>(texture.encoded.data()), length);
            if (!input || !texture.ReadExtent() || texture.width > maxTextureExtent || texture.height > maxTextureExtent) {
                error = "preview texture dimensions or encoding are unsupported";
                return false;
            }
            pixels += static_cast<uint64_t>(texture.width) * texture.height;
            if (pixels > pixelBudget) {
                error = "preview textures exceed the decoded pixel budget";
                return false;
            }
        }
        return true;
    }

    // ARPMX003 adds a sorted sparse UV0 channel list after the texture payloads.
    // Values are absolute UVs, stored for each geometry sample in the same order.
    bool ReadAnimatedUvs(std::ifstream& input, std::streamoff fileBytes, std::string& error) {
        uint32_t count = 0;
        input.read(reinterpret_cast<char*>(&count), sizeof(count));
        const auto offset = input.tellg();
        const uint64_t valueCount = static_cast<uint64_t>(count) * frameCount;
        const uint64_t expected = static_cast<uint64_t>(count) * sizeof(uint32_t) + valueCount * sizeof(PreviewUv);
        if (!input || !count || count > vertexCount || offset < 0 || offset > fileBytes ||
            static_cast<uint64_t>(fileBytes - offset) != expected) {
            error = "preview animated UV block size is invalid";
            return false;
        }
        animatedUvIndices.resize(count);
        animatedUvValues.resize(static_cast<size_t>(valueCount));
        input.read(reinterpret_cast<char*>(animatedUvIndices.data()), count * sizeof(uint32_t));
        input.read(reinterpret_cast<char*>(animatedUvValues.data()), static_cast<std::streamsize>(valueCount * sizeof(PreviewUv)));
        if (!input) {
            error = "preview animated UV block is truncated";
            return false;
        }
        for (uint32_t i = 0; i < count; ++i) {
            const auto index = animatedUvIndices[i];
            if (index >= vertexCount || (i && index <= animatedUvIndices[i - 1])) {
                error = "preview animated UV indices must be sorted, unique and in range";
                return false;
            }
            const auto initial = animatedUvValues[i];
            if (initial.u != uvs[index].u || initial.v != uvs[index].v) {
                error = "preview animated UVs do not match the initial UVs";
                return false;
            }
        }
        for (const auto uv : animatedUvValues) {
            if (!std::isfinite(uv.u) || !std::isfinite(uv.v)) {
                error = "preview animated UV coordinate is invalid";
                return false;
            }
        }
        return true;
    }
};

}
