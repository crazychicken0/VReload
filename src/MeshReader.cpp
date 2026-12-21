#include "MeshReader.h"

#include <Windows.h>

namespace
{
    // the engine's buffers may be gone or not be what they look like: a bad read is no hint, not a crash
    bool copyMemory(void* to, const void* from, const std::size_t size)
    {
        __try {
            std::memcpy(to, from, size);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    float halfToFloat(const std::uint16_t half)
    {
        const int exponent = (half >> 10) & 0x1F;
        const float mantissa = static_cast<float>(half & 0x3FF) / 1024.0f;
        const float value = exponent == 0 ? std::ldexp(mantissa, -14) : std::ldexp(1.0f + mantissa, exponent - 15);
        return (half & 0x8000) ? -value : value;
    }
}

namespace vreload
{
    std::vector<RE::NiPoint3> MeshReader::readTriangles(RE::BSTriShape* shape)
    {
        const auto& geometry = shape->GetRuntimeData();
        const auto& counts = shape->GetTriShapeRuntimeData();
        RE::BSGraphics::TriShape mesh{};
        RE::BSGraphics::Buffer vertices{};
        RE::BSGraphics::Buffer indices{};
        if (geometry.skinInstance || !geometry.rendererData || counts.numVertices == 0 || counts.numTriangles == 0 || !copyMemory(&mesh, geometry.rendererData, sizeof(mesh)) ||
            !mesh.vertexBuffer || !mesh.indexBuffer || !copyMemory(static_cast<void*>(&vertices), mesh.vertexBuffer, sizeof(vertices)) ||
            !copyMemory(static_cast<void*>(&indices), mesh.indexBuffer, sizeof(indices)) || !vertices.data || !indices.data || vertices.invalidCpuData || indices.invalidCpuData) {
            return {};
        }
        const std::size_t stride = (mesh.vertexDesc.desc & 0xF) * 4;
        const bool fullPrecision = ((mesh.vertexDesc.desc >> 44) & RE::BSGraphics::Vertex::VF_FULLPREC) != 0;
        std::vector<std::uint8_t> raw(counts.numVertices * stride);
        std::vector<std::uint16_t> corners(static_cast<std::size_t>(counts.numTriangles) * 3);
        if (stride < (fullPrecision ? 12u : 6u) || raw.size() > vertices.maxDataSize || corners.size() * 2 > indices.maxDataSize ||
            !copyMemory(raw.data(), vertices.data, raw.size()) || !copyMemory(corners.data(), indices.data, corners.size() * 2)) {
            return {};
        }
        const auto vertex = [&](const std::uint16_t index) {
            const auto* at = raw.data() + index * stride;
            if (fullPrecision) {
                float p[3];
                std::memcpy(p, at, sizeof(p));
                return RE::NiPoint3(p[0], p[1], p[2]);
            }
            std::uint16_t p[3];
            std::memcpy(p, at, sizeof(p));
            return RE::NiPoint3(halfToFloat(p[0]), halfToFloat(p[1]), halfToFloat(p[2]));
        };
        std::vector<RE::NiPoint3> triangles;
        triangles.reserve(corners.size());
        for (const auto corner : corners) {
            if (corner >= counts.numVertices) {
                return {};
            }
            triangles.push_back(vertex(corner));
        }
        return triangles;
    }
}
