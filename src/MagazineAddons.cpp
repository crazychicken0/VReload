#include "MagazineAddons.h"

#include <toml++/toml.hpp>

namespace
{
    std::string lowerBase(const std::string_view shapeName)
    {
        std::string base(shapeName.substr(0, shapeName.find(':')));
        std::ranges::transform(base, base.begin(), [](const unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return base;
    }

    const std::filesystem::path FOLDER = std::filesystem::path("Data") / "F4SE" / "Plugins" / "VReload" / "Magazines";

    std::optional<RE::NiPoint3> readPoint(const toml::node& value)
    {
        const auto* array = value.as_array();
        if (!array || array->size() != 3 || !std::ranges::all_of(*array, [](const toml::node& n) {
                return n.is_number();
            })) {
            return std::nullopt;
        }
        return RE::NiPoint3(array->get(0)->value_or(0.0f), array->get(1)->value_or(0.0f), array->get(2)->value_or(0.0f));
    }

    std::optional<RE::NiTransform> readHold(const toml::node& value)
    {
        const auto* table = value.as_table();
        const auto* position = table ? table->get("position") : nullptr;
        const auto* rotation = table && table->get("rotation") ? table->get("rotation")->as_array() : nullptr;
        const auto at = position ? readPoint(*position) : std::nullopt;
        if (!at || !rotation || rotation->size() != 3) {
            return std::nullopt;
        }
        RE::NiTransform hold;
        hold.MakeIdentity();
        hold.translate = *at;
        std::array<RE::NiPoint3, 3> rows;
        for (std::size_t i = 0; i < 3; ++i) {
            const auto row = readPoint(*rotation->get(i));
            if (!row) {
                return std::nullopt;
            }
            rows[i] = *row;
            hold.rotate.entry[i].x = row->x;
            hold.rotate.entry[i].y = row->y;
            hold.rotate.entry[i].z = row->z;
        }
        // a turn: three unit axes square to each other, right-handed. Anything else would stretch or mirror the magazine
        constexpr float ROUNDING = 0.02f;
        const auto third = rows[0].Cross(rows[1]);
        const bool isTurn = std::abs(rows[0].Length() - 1.0f) < ROUNDING && std::abs(rows[1].Length() - 1.0f) < ROUNDING && std::abs(rows[0].Dot(rows[1])) < ROUNDING &&
                            (third - rows[2]).Length() < 2.0f * ROUNDING;
        return isTurn ? std::optional(hold) : std::nullopt;
    }
}

namespace vreload
{
    MagazineAddons::FileTimes MagazineAddons::findFiles()
    {
        // in name order, so a later file wins a shape two files give
        FileTimes files;
        std::error_code error;
        for (std::filesystem::directory_iterator it(FOLDER, error), end; !error && it != end; it.increment(error)) {
            std::error_code fileError;
            if (it->is_regular_file(fileError) && it->path().extension() == ".toml") {
                files.emplace_back(it->path(), it->last_write_time(fileError));
            }
        }
        std::ranges::sort(files);
        return files;
    }

    void MagazineAddons::reloadIfChanged()
    {
        if (findFiles() != _loaded) {
            logger::info("Magazine add-ons: a file changed, loading them again");
            load();
        }
    }

    void MagazineAddons::load()
    {
        _ends.clear();
        _holds.clear();
        _loaded = findFiles();
        if (_loaded.empty()) {
            logger::info("Magazine add-ons: none in {}", FOLDER.string());
            return;
        }
        for (const auto& [file, time] : _loaded) {
            const auto name = file.filename().string();
            int ends = 0;
            int holds = 0;
            try {
                const auto table = toml::parse_file(file.string());
                if (const auto* magazines = table["Magazines"].as_table()) {
                    for (const auto& [key, value] : *magazines) {
                        if (const auto end = readPoint(value)) {
                            _ends[lowerBase(key.str())] = *end;
                            ++ends;
                        } else {
                            logger::warn("Magazine add-ons: {}: {} is not [x, y, z]; skipped", name, key.str());
                        }
                    }
                }
                if (const auto* handHolds = table["Holds"].as_table()) {
                    for (const auto& [key, value] : *handHolds) {
                        if (const auto hold = readHold(value)) {
                            _holds[lowerBase(key.str())] = *hold;
                            ++holds;
                        } else {
                            logger::warn("Magazine add-ons: {}: the hold of {} is not {{ position = [x, y, z], rotation = 3 rows of 3 }}, a turn; skipped", name, key.str());
                        }
                    }
                }
                logger::info("Magazine add-ons: {} magazines and {} holds from {}", ends, holds, name);
            } catch (const std::exception& e) {
                logger::warn("Magazine add-ons: {} doesn't parse: {}", name, e.what());
            }
        }
    }

    std::optional<RE::NiTransform> MagazineAddons::findHold(const std::string_view shapeName)
    {
        const auto found = _holds.find(lowerBase(shapeName));
        return found == _holds.end() ? std::nullopt : std::optional(found->second);
    }

    std::optional<RE::NiPoint3> MagazineAddons::find(const std::string_view shapeName)
    {
        const auto found = _ends.find(lowerBase(shapeName));
        if (found == _ends.end()) {
            return std::nullopt;
        }
        return found->second;
    }
}
