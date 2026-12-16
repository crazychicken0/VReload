#pragma once

namespace vreload
{
    /**
     * Where each vanilla magazine goes into its gun from: the open end of its first-person mesh (the *_1.nif files of
     * Fallout4 - Meshes.ba2), in its main shape's own frame, by the shape's name without its ":n" suffix.
     *
     * Measured from the meshes' vertices: the end away from the rounds in the feed lips where the magazine has them, else
     * the end only the longer of a magazine's sizes reaches. VReload puts the mag well there, through the shape's own
     * world transform, so it holds on any receiver the magazine fits.
     */
    struct MagazineEnd
    {
        std::string_view shape;
        float x, y, z;
    };

    inline constexpr std::array<MagazineEnd, 18> MAGAZINE_ENDS{ {
        { "Magazine", 0.02f, -0.35f, -6.24f }, // 10mmMag01_1.nif (10mm)
        { "LargeMagazine", 0.02f, -3.03f, -14.35f }, // 10mmMagLarge_1.nif (10mm)
        { "CombatRifleBoxMag", 0.00f, 0.34f, -15.67f }, // CombatShotgun\BoxMag_1.nif
        { "CombatShotgunMediumMag", 0.23f, -1.06f, -11.50f }, // CombatShotgunMediumMag_1.nif
        { "CombatShotgunSmallMag", 0.09f, 1.46f, -7.63f }, // CombatShotgunSmallMag_1.nif
        { "CombatShotgunDrumMagazine", 0.13f, -0.22f, -8.29f }, // CombatShotgun\DrumMag_1.nif
        { "TGunDrumMagSmall", -1.76f, 3.22f, -4.24f }, // TGunDrumMagSmall_1.nif (submachine gun)
        { "TGunDrumMag", -1.99f, 3.62f, -7.91f }, // TGunDrumMag_1.nif (submachine gun)
        { "CovertSidearmMagazineLarge", 0.00f, -1.43f, -7.21f }, // CovertSidearmMagazineLarge_1.nif (deliverer)
        { "CovertSidearmMagazine", -0.00f, -0.72f, -3.94f }, // CovertSidearmMagazine_1.nif (deliverer)
        { "PipeRifle45MagSmall", -4.02f, -0.51f, -0.09f }, // HandMade\Magazines\45StraightMagShort_1.nif (pipe guns)
        { "PipeRifle45Mag", -9.34f, -0.62f, -0.09f }, // HandMade\Magazines\45StraightMag_1.nif (pipe guns)
        { "PipeRifleDrumMag", 2.45f, 3.06f, -9.35f }, // HandMade\Magazines\PipeRifleDrumMag_1.nif (pipe guns)
        { "308MagExtended", 0.06f, 0.48f, -11.60f }, // HuntingRifle\308LargeMag_1.nif
        { "308MagLarge", 0.03f, -0.51f, -5.23f }, // HuntingRifle\308MediumMag_1.nif
        { "308MagSmall", 0.05f, -0.67f, -1.80f }, // HuntingRifle\308SmallMag_1.nif
        { "DrumMag", -9.45f, -2.58f, -7.78f }, // MachineGun\MGMagDrum_1.nif (assault rifle)
        { "MachineGunMagStraight", -13.23f, -0.17f, -0.01f }, // MachineGun\MGMagStraight_1.nif (assault rifle)
    } };

    // the open end of a magazine shape by its name ("PipeRifle45MagSmall:0"), in the shape's own frame
    inline std::optional<RE::NiPoint3> findMagazineEnd(const std::string_view shapeName)
    {
        const auto base = shapeName.substr(0, shapeName.find(':'));
        for (const auto& end : MAGAZINE_ENDS) {
            if (end.shape.size() == base.size() && _strnicmp(end.shape.data(), base.data(), base.size()) == 0) {
                return RE::NiPoint3(end.x, end.y, end.z);
            }
        }
        return std::nullopt;
    }
}
