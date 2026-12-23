#include "AnimGuard.h"

#include <cfloat>

/**
 * Fallout 4 VR 1.2.72, NiControllerSequence::SetInterpsWeightAndTime (141c979f0), read off the game's code.
 */
namespace
{
    // a sequence's part: InterpArrayItem
    struct SequencePart
    {
        void* interpolator; // 00
        void* controller; // 08
        std::byte* blend; // 10: NiBlendInterpolator
        std::uint8_t blendIndex; // 18
    };

    static_assert(sizeof(SequencePart) == 0x20);

    // NiBlendInterpolator's members
    constexpr std::size_t BLEND_FLAGS = 0x18;
    constexpr std::size_t BLEND_COUNT = 0x1A;
    constexpr std::size_t BLEND_SINGLE_INDEX = 0x1B;
    constexpr std::size_t BLEND_ARRAY = 0x20;
    constexpr std::size_t BLEND_SINGLE_TIME = 0x34;
    constexpr std::size_t BLEND_SUMS = 0x38; // three floats, worked out again when they are -FLT_MAX
    constexpr std::uint8_t BLEND_RECOMPUTE = 4;

    // one of its array's items
    constexpr std::size_t ITEM_SIZE = 0x20;
    constexpr std::size_t ITEM_WEIGHT = 0x08;
    constexpr std::size_t ITEM_EASE = 0x14;
    constexpr std::size_t ITEM_TIME = 0x18;

    // the function's start: the jump takes its first 14 bytes, and its loop starts after them
    constexpr std::array<std::uint8_t, 16> EXPECTED{ 0x45, 0x33, 0xC0, 0x4C, 0x8B, 0xC9, 0x44, 0x39, 0x41, 0x18, 0x76, 0x75, 0x0F, 0x1F, 0x40, 0x00 };

    template <class T>
    T& at(std::byte* object, const std::size_t offset)
    {
        return *reinterpret_cast<T*>(object + offset);
    }

    // on whatever thread animates: nothing here but the parts, and an atomic
    void setInterpsWeightAndTime(const RE::NiControllerSequence* sequence, const float weight, const float ease, const float time)
    {
        auto* parts = reinterpret_cast<SequencePart*>(sequence->interpArray);
        for (std::uint32_t i = 0; i < sequence->arraySize; ++i) {
            auto* blend = parts[i].blend;
            if (!blend) {
                continue;
            }
            const auto index = parts[i].blendIndex;
            if (at<std::uint8_t>(blend, BLEND_COUNT) == 1 && index == at<std::uint8_t>(blend, BLEND_SINGLE_INDEX)) {
                at<float>(blend, BLEND_SINGLE_TIME) = time;
                continue;
            }
            auto* items = at<std::byte*>(blend, BLEND_ARRAY);
            if (!items) {
                static std::atomic<bool> logged = false;
                if (!logged.exchange(true)) {
                    logger::warn("Animation guard: part {} of the animation '{}' has no blend slots; left out, where the game would have crashed", i, sequence->name.c_str());
                }
                continue;
            }
            auto* item = items + index * ITEM_SIZE;
            at<float>(item, ITEM_TIME) = time;
            at<float>(item, ITEM_WEIGHT) = weight;
            at<float>(item, ITEM_EASE) = ease;
            for (std::size_t sum = 0; sum < 3; ++sum) {
                at<float>(blend, BLEND_SUMS + sum * sizeof(float)) = -FLT_MAX;
            }
            at<std::uint8_t>(blend, BLEND_FLAGS) |= BLEND_RECOMPUTE;
        }
    }
}

namespace vreload
{
    void AnimGuard::install()
    {
        const auto function = REL::ID(1505243).address();
        if (std::memcmp(reinterpret_cast<const void*>(function), EXPECTED.data(), EXPECTED.size()) != 0) {
            logger::warn("Animation guard: the game's function isn't as expected (another mod's hook?); left alone");
            return;
        }
        // jmp [rip+0], and the address after it
        std::array<std::uint8_t, 14> jump{ 0xFF, 0x25 };
        const auto target = reinterpret_cast<std::uintptr_t>(&setInterpsWeightAndTime);
        std::memcpy(jump.data() + 6, &target, sizeof(target));
        REL::safe_write(function, jump.data(), jump.size());
        logger::info("Animation guard: installed");
    }
}
