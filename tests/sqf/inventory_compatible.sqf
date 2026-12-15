// compatibleMagazines: magazines[] and the CfgMagazineWells entries of
// magazineWell[] per muzzle, in config order and spelling, without
// duplicates; the ammo form lists every CfgMagazines class firing it.
configparse__ '
class CfgAmmo
{
    class cm_bullet { simulation = "shotBullet"; };
    class cm_grenade { simulation = "shotShell"; };
    class cm_cluster { simulation = "shotSubmunitions"; };
    class cm_rocket { simulation = "shotMissile"; };
    class cm_unused { simulation = "shotBullet"; };
};
class CfgMagazines
{
    class cm_mag_30 { ammo = "cm_bullet"; count = 30; };
    class cm_mag_tracer { ammo = "cm_bullet"; count = 30; };
    class cm_mag_drum { ammo = "CM_Bullet"; count = 100; };
    class cm_he { ammo = "cm_grenade"; count = 1; };
    class cm_he_3 { ammo = "cm_grenade"; count = 3; };
    class cm_cluster_mag { ammo = "cm_cluster"; count = 1; };
    class cm_rocket_mag { ammo = "cm_rocket"; count = 1; };
};
class CfgMagazineWells
{
    class CM_Rifle_Well
    {
        Vanilla[] = { "cm_mag_tracer", "CM_Mag_30" };
        ThirdParty[] = { "cm_mag_drum", "cm_mod_mag" };
    };
    class CM_GL_Well { Vanilla[] = { "cm_he_3" }; };
};
class CfgWeapons
{
    class cm_rifle_base
    {
        magazines[] = { "cm_mag_30" };
        magazineWell[] = { "CM_Rifle_Well", "cm_missing_well" };
    };
    class cm_rifle: cm_rifle_base {};
    class cm_rifle_gl: cm_rifle_base
    {
        muzzles[] = { "this", "GL" };
        class GL { magazines[] = { "cm_he" }; magazineWell[] = { "CM_GL_Well" }; };
    };
    class cm_launcher { magazines[] = {}; };
};
';
[
    ["assertEqual", ["weapon: magazines[] then the wells, config spelling, no duplicates", { compatibleMagazines "cm_rifle" }],
        ["cm_mag_30", "cm_mag_tracer", "cm_mag_drum", "cm_mod_mag"]],
    ["assertEqual", ["weapon: every muzzle, the class name in any case", { compatibleMagazines "CM_RIFLE_GL" }],
        ["cm_mag_30", "cm_mag_tracer", "cm_mag_drum", "cm_mod_mag", "cm_he", "cm_he_3"]],
    ["assertEqual", ["weapon without magazines", { compatibleMagazines "cm_launcher" }], []],
    ["assertEqual", ["[weapon, muzzle]: one muzzle, 'this' or the weapon's name is the primary one", {
        [
            compatibleMagazines ["cm_rifle_gl", "GL"],
            compatibleMagazines ["cm_rifle_gl", "gl"],
            compatibleMagazines ["cm_rifle_gl", "this"],
            compatibleMagazines ["cm_rifle_gl", "cm_rifle_gl"],
            compatibleMagazines ["cm_rifle", "this"]
        ]
    }], [
        ["cm_he", "cm_he_3"],
        ["cm_he", "cm_he_3"],
        ["cm_mag_30", "cm_mag_tracer", "cm_mag_drum", "cm_mod_mag"],
        ["cm_mag_30", "cm_mag_tracer", "cm_mag_drum", "cm_mod_mag"],
        ["cm_mag_30", "cm_mag_tracer", "cm_mag_drum", "cm_mod_mag"]
    ]],
    ["assertEqual", ["[weapon, muzzle]: unknown muzzle or weapon", {
        [compatibleMagazines ["cm_rifle", "GL"], compatibleMagazines ["cm_rifle_gl", "UGL"], compatibleMagazines ["cm_nothing", "this"]]
    }], [[], [], []]],
    ["assertEqual", ["ammo: every magazine firing it, the ammo name in any case", {
        [compatibleMagazines "cm_bullet", compatibleMagazines "CM_GRENADE", compatibleMagazines "cm_unused"]
    }], [["cm_mag_30", "cm_mag_tracer", "cm_mag_drum"], ["cm_he", "cm_he_3"], []]],
    ["assertEqual", ["ammo: none for submunition and missile ammo", {
        [compatibleMagazines "cm_cluster", compatibleMagazines "cm_rocket"]
    }], [[], []]],
    ["assertEqual", ["neither a weapon nor ammo in the config", {
        [compatibleMagazines "", compatibleMagazines "cm_mag_30", compatibleMagazines "arifle_MX_F"]
    }], [[], [], []]]
]
