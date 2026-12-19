#include "ReloadHints.h"

#include "Config.h"
#include "core/common/MatrixUtils.h"
#include "vr/game/VRPlayerNodes.h"
#include "vr/render/PrimitiveDrawRenderer.h"

namespace
{
    // game units (one is about 1.4 cm)
    constexpr float ARROW_SHORTEST = 7.0f;
    constexpr float ARROW_WIDTH = 0.9f;
    constexpr float ARROW_HEAD_LENGTH = 2.6f;
    constexpr float ARROW_HEAD_WIDTH = 2.8f;
    // over the hand that holds the part
    constexpr float ARROW_LIFT = 3.5f;
    constexpr float GRIP_RING = 1.6f;
    constexpr float SPOT_RING = 3.5f;
    constexpr float PULSE_SECONDS = 1.1f;
    // the most triangles a glowing part draws; a denser mesh is thinned out
    constexpr std::size_t MOST_TRIANGLES = 3500;

    struct State
    {
        render::PrimitiveDraw frame;
        bool published = false; // the last frame had something in it
        // the glowing part's triangles, three corners each in their shape's own space, by the shape's mesh
        const RE::NiAVObject* part = nullptr;
        std::map<const void*, std::vector<RE::NiPoint3>> meshes;
    };

    State& state()
    {
        static State instance;
        return instance;
    }

    render::PrimitiveDrawRenderer& layer()
    {
        static render::PrimitiveDrawRenderer instance("VReload hints", render::DRAW_ORDER_HINTS, /*occluded*/ false);
        return instance;
    }

    // the player's color for the hints (sHintColor)
    render::Color hologram(const float alpha)
    {
        const auto& c = vreload::g_config.hintColor;
        return render::Color::rgba(c[0], c[1], c[2], static_cast<std::uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
    }

    // 0 to 1 and back
    float pulse()
    {
        const auto now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        return 0.5f + 0.5f * static_cast<float>(std::sin(now * 6.2831853 / PULSE_SECONDS));
    }

    RE::NiPoint3 eyes()
    {
        const auto* nodes = game::getVRPlayerNodes();
        return nodes && nodes->hmdNode ? nodes->hmdNode->world.translate : RE::NiPoint3();
    }

    RE::NiPoint3 unit(const RE::NiPoint3& v)
    {
        const float length = std::sqrt(v.Dot(v));
        return length > 1e-5f ? v / length : RE::NiPoint3();
    }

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

    /**
     * A shape's triangles from the copy of its mesh the engine keeps in memory; empty when it keeps none.
     */
    std::vector<RE::NiPoint3> readTriangles(RE::BSTriShape* shape)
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

    // the shapes shown under the part, each with its triangles
    void findShapes(RE::NiAVObject* object, std::vector<std::pair<RE::NiAVObject*, const std::vector<RE::NiPoint3>*>>& found)
    {
        if (!object || object->GetAppCulled()) {
            return;
        }
        if (auto* shape = object->IsTriShape()) {
            const void* key = shape->GetRuntimeData().rendererData;
            auto& meshes = state().meshes;
            auto mesh = meshes.find(key);
            if (mesh == meshes.end()) {
                mesh = meshes.emplace(key, readTriangles(shape)).first;
            }
            if (!mesh->second.empty()) {
                found.emplace_back(object, &mesh->second);
            }
            return;
        }
        if (auto* node = object->IsNode()) {
            for (auto& child : node->children) {
                findShapes(child.get(), found);
            }
        }
    }

    // a ring that faces the player
    void addRing(const RE::NiPoint3& center, const float radius, const float width, const render::Color& color)
    {
        const auto toEyes = unit(eyes() - center);
        const auto right = unit(toEyes.Cross(std::abs(toEyes.z) > 0.95f ? RE::NiPoint3(1.0f, 0.0f, 0.0f) : RE::NiPoint3(0.0f, 0.0f, 1.0f)));
        const auto up = right.Cross(toEyes);
        constexpr int SIDES = 28;
        for (int i = 0; i < SIDES; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / SIDES;
            const float b = 6.2831853f * static_cast<float>(i + 1) / SIDES;
            const auto from = right * std::cos(a) + up * std::sin(a);
            const auto to = right * std::cos(b) + up * std::sin(b);
            state().frame.addQuad(center + from * radius, center + to * radius, center + to * (radius + width), center + from * (radius + width), color);
        }
    }
}

namespace vreload
{
    void ReloadHints::showPart(RE::NiAVObject* part, const RE::NiPoint3& grip)
    {
        const float glow = pulse();
        if (part) {
            auto& s = state();
            if (s.part != part) {
                s.part = part;
                s.meshes.clear();
            }
            std::vector<std::pair<RE::NiAVObject*, const std::vector<RE::NiPoint3>*>> shapes;
            findShapes(part, shapes);
            std::size_t total = 0;
            for (const auto& [object, triangles] : shapes) {
                total += triangles->size() / 3;
            }
            const std::size_t every = total / MOST_TRIANGLES + 1;
            const auto viewer = eyes();
            for (const auto& [object, triangles] : shapes) {
                for (std::size_t i = 0; i + 2 < triangles->size(); i += 3 * every) {
                    const auto a = common::MatrixUtils::localToWorldPoint(object->world, (*triangles)[i]);
                    const auto b = common::MatrixUtils::localToWorldPoint(object->world, (*triangles)[i + 1]);
                    const auto c = common::MatrixUtils::localToWorldPoint(object->world, (*triangles)[i + 2]);
                    // brighter where the surface turns away, so its shape reads
                    const float facing = std::abs(unit((b - a).Cross(c - a)).Dot(unit(viewer - a)));
                    s.frame.addTriangle(a, b, c, hologram((0.18f + 0.32f * (1.0f - facing)) * (0.55f + 0.45f * glow)));
                }
            }
        }
        addRing(grip, GRIP_RING + 0.5f * glow, 0.25f, hologram(0.45f + 0.45f * glow));
    }

    void ReloadHints::showArrow(std::vector<RE::NiPoint3> way)
    {
        if (way.size() < 2) {
            return;
        }
        float length = 0.0f;
        for (std::size_t i = 1; i < way.size(); ++i) {
            length += (way[i] - way[i - 1]).Length();
        }
        // which way a short or nearly done move goes still has to be seen
        auto direction = unit(way.back() - way[way.size() - 2]);
        if (direction.Dot(direction) < 0.5f) {
            direction = unit(way.back() - way.front());
        }
        if (direction.Dot(direction) < 0.5f) {
            return;
        }
        if (length < ARROW_SHORTEST) {
            way.push_back(way.back() + direction * (ARROW_SHORTEST - length));
        }

        // it nudges along its way
        const auto offset = RE::NiPoint3(0.0f, 0.0f, ARROW_LIFT) + direction * (1.2f * pulse());
        const auto viewer = eyes();
        const auto sideOf = [&](const RE::NiPoint3& at, const RE::NiPoint3& along) {
            return unit(along.Cross(viewer - at));
        };
        auto& frame = state().frame;
        const auto last = static_cast<float>(way.size() - 1);
        for (std::size_t i = 1; i < way.size(); ++i) {
            const auto from = way[i - 1] + offset;
            const auto to = way[i] + offset;
            const auto side = sideOf(from, to - from) * (ARROW_WIDTH * 0.5f);
            const auto tail = hologram(0.15f + 0.65f * static_cast<float>(i - 1) / last);
            const auto tip = hologram(0.15f + 0.65f * static_cast<float>(i) / last);
            frame.addQuad(from - side, from + side, to + side, to - side, tail, tail, tip, tip);
        }
        const auto neck = way.back() + offset;
        const auto side = sideOf(neck, direction) * (ARROW_HEAD_WIDTH * 0.5f);
        frame.addTriangle(neck - side, neck + side, neck + direction * ARROW_HEAD_LENGTH, hologram(0.9f));
    }

    void ReloadHints::showSpot(const RE::NiPoint3& center)
    {
        const float glow = pulse();
        addRing(center, SPOT_RING - 1.0f * glow, 0.3f, hologram(0.4f + 0.5f * glow));
    }

    void ReloadHints::showLabel(const std::string_view text, const RE::NiPoint3& at)
    {
        state().frame.addBillboardText(text, at + RE::NiPoint3(0.0f, 0.0f, ARROW_LIFT + 2.5f), hologram(0.95f), 1.6f);
    }

    void ReloadHints::publish()
    {
        auto& s = state();
        const bool any = !s.frame.empty();
        if (any || s.published) {
            if (any) {
                layer().ensureInstalled();
                s.frame.viewerPosition = eyes();
            }
            layer().publish(std::move(s.frame));
            s.frame = {};
            s.published = any;
        }
    }
}
