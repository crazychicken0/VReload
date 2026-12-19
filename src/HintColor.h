#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vreload
{
    // a color's red, green and blue, 0 to 255
    using HintColor = std::array<std::uint8_t, 3>;

    inline constexpr HintColor DEFAULT_HINT_COLOR{ 26, 255, 128 };

    /**
     * The hints' color (sHintColor): one of the names the installer and the settings page offer, or "#RRGGBB"; nothing
     * for any other text. Plain std, so it is unit tested.
     */
    constexpr std::optional<HintColor> parseHintColor(const std::string_view text)
    {
        constexpr std::array<std::pair<std::string_view, HintColor>, 6> NAMES{ {
            { "green", DEFAULT_HINT_COLOR },
            { "blue", { 60, 170, 255 } },
            { "amber", { 255, 176, 32 } },
            { "red", { 255, 64, 48 } },
            { "pink", { 255, 90, 200 } },
            { "white", { 235, 245, 255 } },
        } };
        for (const auto& [name, color] : NAMES) {
            if (name == text) {
                return color;
            }
        }
        if (text.size() != 7 || text[0] != '#') {
            return std::nullopt;
        }
        HintColor color{};
        for (std::size_t i = 0; i < 6; ++i) {
            const char c = text[i + 1];
            int digit = 0;
            if (c >= '0' && c <= '9') {
                digit = c - '0';
            } else if (c >= 'a' && c <= 'f') {
                digit = c - 'a' + 10;
            } else if (c >= 'A' && c <= 'F') {
                digit = c - 'A' + 10;
            } else {
                return std::nullopt;
            }
            color[i / 2] = static_cast<std::uint8_t>(color[i / 2] * 16 + digit);
        }
        return color;
    }
}
