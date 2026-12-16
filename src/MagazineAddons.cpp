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
}

namespace vreload
{
    void MagazineAddons::load()
    {
        _ends.clear();
        const std::filesystem::path folder = std::filesystem::path("Data") / "F4SE" / "Plugins" / "VReload" / "Magazines";
        std::error_code error;
        if (!std::filesystem::is_directory(folder, error)) {
            logger::info("Magazine add-ons: none ({} not found)", folder.string());
            return;
        }
        // in name order, so a later file wins a shape two files give
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".toml") {
                files.push_back(entry.path());
            }
        }
        std::ranges::sort(files);
        for (const auto& file : files) {
            int count = 0;
            try {
                const auto table = toml::parse_file(file.string());
                if (const auto* magazines = table["Magazines"].as_table()) {
                    for (const auto& [key, value] : *magazines) {
                        const auto* array = value.as_array();
                        if (!array || array->size() != 3) {
                            logger::warn("Magazine add-ons: {}: {} is not [x, y, z]; skipped", file.filename().string(), key.str());
                            continue;
                        }
                        RE::NiPoint3 end;
                        end.x = array->get(0)->value_or(0.0f);
                        end.y = array->get(1)->value_or(0.0f);
                        end.z = array->get(2)->value_or(0.0f);
                        _ends[lowerBase(key.str())] = end;
                        ++count;
                    }
                }
                logger::info("Magazine add-ons: {} magazines from {}", count, file.filename().string());
            } catch (const std::exception& e) {
                logger::warn("Magazine add-ons: {} doesn't parse: {}", file.filename().string(), e.what());
            }
        }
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
