#pragma once

namespace vreload
{
    /**
     * Magazines described by add-ons: the files Data\F4SE\Plugins\VReload\Magazines\*.toml, which other mods ship for
     * their guns' magazines (docs/ADDONS.md). Each gives a magazine shape's open end, in the shape's own frame:
     *
     *     [Magazines]
     *     MyRifleMag = [0.0, -0.4, -9.5]
     *
     * and, optionally, how the offhand holds it: the shape in the wrist's space (the LArm_Hand bone), the rows of the
     * rotation being where the shape's x, y and z axes point there:
     *
     *     [Holds]
     *     MyRifleMag = { position = [8.3, -5.8, 2.9], rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]] }
     *
     * They win over the built-in table (MagazineTable.h) and over the reload animation's hold, so an add-on can correct a
     * vanilla magazine too. Loaded when the game finishes loading, and again when a file changes. Game thread only.
     */
    class MagazineAddons
    {
    public:
        static void load();
        // loads the files again if one was added, removed or saved since: a hold is tuned with the game running
        static void reloadIfChanged();
        [[nodiscard]] static std::optional<RE::NiPoint3> find(std::string_view shapeName);
        [[nodiscard]] static std::optional<RE::NiTransform> findHold(std::string_view shapeName);

    private:
        // by the shape's name without its ":n" suffix, lowercased
        inline static std::unordered_map<std::string, RE::NiPoint3> _ends;
        inline static std::unordered_map<std::string, RE::NiTransform> _holds;
        using FileTimes = std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>>;
        static FileTimes findFiles();
        inline static FileTimes _loaded;
    };
}
