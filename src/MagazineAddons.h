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
     * They win over the built-in table (MagazineTable.h), so an add-on can correct a vanilla magazine too. Loaded once,
     * on the game thread, when the game finishes loading.
     */
    class MagazineAddons
    {
    public:
        static void load();
        [[nodiscard]] static std::optional<RE::NiPoint3> find(std::string_view shapeName);

    private:
        // by the shape's name without its ":n" suffix, lowercased
        inline static std::unordered_map<std::string, RE::NiPoint3> _ends;
    };
}
