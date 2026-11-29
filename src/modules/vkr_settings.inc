/* Part of module vkr (included by vkr.c, which holds what all parts share): the settings
 * menu's table (vkr_menu.h; its second column, from MENU_COLUMN on, holds the enhanced
 * options, research 86) and the settings read from [vkr] in mm2fix.ini at the start. */

/* The picture's lines (research 106): the race's size (module display's [display] Width and
 * Height: -1 the game's own setting, 0 the screen's), edge smoothing and texture filtering
 * (both made when our renderer starts, so they apply at the next start and are saved at once). */
static int g_race_size[2];
static const int g_race_sizes[] = { -1, -1, 1280, 720, 1920, 1080, 2560, 1440, 3840, 2160, 0, 0 };
static const char *const g_race_size_names[] = { "GAME SETTING", "1280X720 (720P)", "1920X1080 (1080P)", "2560X1440 (1440P)", "3840X2160 (4K)", "SCREEN" };
static int g_max_fps;   /* module display's [display] MaxFps: -1 the screen's refresh rate, 0 none */
static const int g_fps_codes[] = { 30, 60, 80, 100, 120, 144, -1, 0 };
static const char *const g_fps_names[] = { "30 FPS", "60 FPS", "80 FPS", "100 FPS", "120 FPS", "144 FPS", "SCREEN REFRESH RATE", "UNLIMITED" };
static const int g_msaa_codes[] = { 1, 2, 4, 8 };
static const char *const g_msaa_names[] = { "OFF", "2X", "4X", "8X" };
static const int g_aniso_codes[] = { 1, 2, 4, 8, 16 };
static const char *const g_aniso_names[] = { "TRILINEAR", "2X ANISOTROPIC", "4X ANISOTROPIC", "8X ANISOTROPIC", "16X ANISOTROPIC" };

static menu_item g_menu[] = {
    { "MODERN LOOK", MENU_SWITCH, &g_modern, "Modern", 0, 0 },
    { "EXPOSURE", MENU_PERCENT, &g_exposure, "Exposure", 5, 300 },
    { "LIGHT AND SHADE", MENU_HEADING, NULL, NULL, 0, 0 },
    { "SUN SHADOWS", MENU_SWITCH, &g_shadows, "Shadows", 0, 0 },
    { "SHADOW STRENGTH", MENU_PERCENT, &g_shadow_strength, "ShadowStrength", 10, 100 },
    { "AMBIENT OCCLUSION", MENU_SWITCH, &g_ao, "AmbientOcclusion", 0, 0 },
    { "OCCLUSION STRENGTH", MENU_PERCENT, &g_ao_strength, "AoStrength", 10, 200 },
    { "NIGHT LIGHTS", MENU_SWITCH, &g_lights, "Lights", 0, 0 },
    { "LAMP STRENGTH", MENU_PERCENT, &g_light_strength, "LightStrength", 10, 300 },
    { "HEADLIGHT BEAMS", MENU_SWITCH, &g_headlights, "Headlights", 0, 0 },
    { "HEADLIGHT STRENGTH", MENU_PERCENT, &g_head_strength, "HeadlightStrength", 10, 300 },
    { "REFLECTIONS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "REFLECTIONS", MENU_SWITCH, &g_refl, "Reflections", 0, 0 },
    { "REFLECTION STRENGTH", MENU_PERCENT, &g_refl_strength, "ReflectionStrength", 10, 200 },
    { "RAIN RINGS", MENU_PERCENT, &g_rain_rings, "RainRings", 25, 200 },
    { "PUDDLES IN TRACKS AND JOINTS", MENU_PERCENT, &g_puddles, "Puddles", 25, 100 },
    { "SURFACES", MENU_HEADING, NULL, NULL, 0, 0 },
    { "WINDOW GLASS FROM MAPS", MENU_SWITCH, &g_detail, "Detail", 0, 0 },
    { "WINDOW RELIEF", MENU_CM, &g_relief, "Relief", 5, 60 },
    { "GROUND", MENU_HEADING, NULL, NULL, 0, 0 },
    { "GROUND DETAIL", MENU_SWITCH, &g_ground_on, "Ground", 0, 0 },
    { "GROUND GRAIN", MENU_PERCENT, &g_ground_detail, "GroundDetail", 10, 200 },
    { "PAVEMENT JOINTS", MENU_CM, &g_joints, "Joints", 1, 6 },
    { "TYRE WEAR ON ROADS", MENU_PERCENT, &g_tyre_wear, "TyreWear", 10, 200 },
    { "GRASS BLADES", MENU_PERCENT, &g_grass_depth, "GrassDepth", 25, 200 },
    { "PLANTS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "WIND AND PLANT DETAIL", MENU_SWITCH, &g_plants_on, "Plants", 0, 0 },
    { "WIND IN PALMS AND TREES", MENU_PERCENT, &g_wind, "Wind", 10, 300 },
    { "TRUNK AND LEAF DETAIL", MENU_PERCENT, &g_plant_detail, "PlantDetail", 10, 200 },
    { "PICTURE", MENU_HEADING, NULL, NULL, 0, 0 },
    { "RACE RESOLUTION", MENU_SIZE, g_race_size, "Width", 0, 0, "display", "Height", g_race_sizes, g_race_size_names, 6, "NEXT RACE. OTHER SIZES: WIDTH/HEIGHT UNDER DISPLAY IN MM2FIX.INI OR MM2FIX-GRAPHICS.INI", 0 },
    { "FRAME RATE LIMIT", MENU_CHOICE, &g_max_fps, "MaxFps", 0, 0, "display", NULL, g_fps_codes, g_fps_names, 8, "APPLIES AT ONCE. SAVE TO KEEP IT", 0 },
    { "EDGE SMOOTHING (MSAA)", MENU_CHOICE, &g_options.msaa, "Msaa", 0, 0, NULL, NULL, g_msaa_codes, g_msaa_names, 4, "APPLIES AT THE NEXT START OF THE GAME (SAVED)", 1 },
    { "TEXTURE FILTERING", MENU_CHOICE, &g_options.anisotropy, "Anisotropy", 0, 0, NULL, NULL, g_aniso_codes, g_aniso_names, 5, "APPLIES AT THE NEXT START OF THE GAME (SAVED)", 1 },
    { "SETTINGS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "SAVE AS DEFAULT", MENU_SAVE, NULL, NULL, 0, 0 },
    /* the enhanced options (research 86 on): each off as shipped; the base look is the column before */
    { "ENHANCED OPTIONS", MENU_COLUMN, NULL, NULL, 0, 0 },
    { "MOTION", MENU_HEADING, NULL, NULL, 0, 0 },
    { "TEMPORAL SMOOTHING (TAA)", MENU_SWITCH, &g_taa, "Taa", 0, 0 },
    { "TAA SHARPENING", MENU_PERCENT, &g_taa_sharpen, "TaaSharpen", 10, 100 },
    { "MOTION BLUR", MENU_SWITCH, &g_mblur, "MotionBlur", 0, 0 },
    { "MOTION BLUR SHUTTER", MENU_PERCENT, &g_mblur_strength, "MotionBlurStrength", 10, 100 },
    { "CAMERA", MENU_HEADING, NULL, NULL, 0, 0 },
    { "BLOOM", MENU_SWITCH, &g_bloom, "Bloom", 0, 0 },
    { "BLOOM STRENGTH", MENU_PERCENT, &g_bloom_strength, "BloomStrength", 10, 300 },
    { "AUTOMATIC EXPOSURE", MENU_SWITCH, &g_autoexp, "AutoExposure", 0, 0 },
    { "EXPOSURE ADAPTATION", MENU_PERCENT, &g_autoexp_strength, "AutoExposureStrength", 10, 100 },
    { "SKY AND AIR", MENU_HEADING, NULL, NULL, 0, 0 },
    { "PHYSICAL SKY", MENU_SWITCH, &g_sky, "Sky", 0, 0 },
    { "SKY STRENGTH", MENU_PERCENT, &g_sky_strength, "SkyStrength", 10, 100 },
    { "DISTANCE FOG", MENU_SWITCH, &g_fog, "Fog", 0, 0 },
    { "FOG CLEAR FOR LONGER", MENU_PERCENT, &g_fog_strength, "FogStrength", 10, 300 },
    { "FOG LYING LOW", MENU_PERCENT, &g_fog_low, "FogLow", 0, 100 },
    { "VOLUMETRIC LIGHT", MENU_SWITCH, &g_vol, "Volumetric", 0, 0 },
    { "VOLUMETRIC STRENGTH", MENU_PERCENT, &g_vol_strength, "VolumetricStrength", 10, 500 },
    { "VOLUMETRIC REACH", MENU_PERCENT, &g_vol_reach, "VolumetricReach", 100, 1000 },
    { "LENS FLARE", MENU_SWITCH, &g_flare, "Flare", 0, 0 },
    { "LENS FLARE STRENGTH", MENU_PERCENT, &g_flare_strength, "FlareStrength", 10, 300 },
    { "MATERIALS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "PHYSICAL MATERIALS", MENU_SWITCH, &g_materials, "Materials", 0, 0 },
    { "MATERIAL SHINE", MENU_PERCENT, &g_material_shine, "MaterialShine", 10, 300 },
};

/* The race's size and the frame limit, as the menu has them, to module display (the size it takes at the next race, the limit at once). */
static void apply_display(void) { display_set_race_size(g_race_size[0], g_race_size[1]); display_set_max_fps(g_max_fps); }

/* The files mm2fix.<name> in the game folder switch the enhanced options (scripts/ctl.sh). */
static void enhanced_files(void)
{
    static const struct { const char *file, *what; int *on; } sw[] = {
        { "taa", "temporal smoothing", &g_taa }, { "bloom", "bloom", &g_bloom }, { "exposure", "automatic exposure", &g_autoexp }, { "motionblur", "motion blur", &g_mblur },
        { "sky", "sky", &g_sky }, { "fog", "fog", &g_fog }, { "volumetric", "volumetric light", &g_vol }, { "flare", "lens flare", &g_flare }, { "materials", "materials", &g_materials },
    };
    unsigned k;
    for (k = 0; k < sizeof(sw) / sizeof(sw[0]); k++) {
        char file[MAX_PATH];
        snprintf(file, sizeof(file), "%smm2fix.%s", game_dir(), sw[k].file);
        if (DeleteFileA(file)) { *sw[k].on = !*sw[k].on; log_printf("vkr: %s %s (modern mode only)", sw[k].what, *sw[k].on ? "on" : "off"); }
    }
}

static void read_settings(void)
{
    g_swallow_only = cfg_int("vkr", "Swallow", 0);
    g_verify_frames = cfg_int("vkr", "Verify", 0);
    g_report_at = cfg_int("vkr", "Report", 0);
    g_options.msaa = cfg_int("vkr", "Msaa", 2); /* (4 until research 106) */
    g_max_fps = cfg_int("display", "MaxFps", -1);
    g_race_size[0] = cfg_int("display", "Width", 0); g_race_size[1] = cfg_int("display", "Height", 0);
    g_options.anisotropy = cfg_int("vkr", "Anisotropy", 16);
    g_options.copy_to_window = cfg_int("vkr", "CopyToWindow", 0); /* the route a set resolution takes, at the window's size too (research 64) */
    g_want_active = cfg_int("vkr", "Active", 1);
    g_layer_walls = cfg_int("vkr", "LayerWalls", 1);
    g_show_kinds = cfg_int("vkr", "ShowKinds", 0);
    g_modern = cfg_int("vkr", "Modern", 0);
    g_lights = cfg_int("vkr", "Lights", 1);                          /* in the modern mode: lamps light what is near them */
    g_light_strength = (float)cfg_int("vkr", "LightStrength", 100) / 100.0f; /* percent */
    g_head_strength = (float)cfg_int("vkr", "HeadlightStrength", 100) / 100.0f; /* percent */
    g_dusk_beams = (float)cfg_int("vkr", "DuskHeadlights", 35) / 100.0f;      /* percent of the night strength while the street lamps are not lit */
    g_rain_rings = (float)cfg_int("vkr", "RainRings", 25) / 100.0f; /* in rain: drops' rings on puddles and water; 0 = none */
    g_detail = cfg_int("vkr", "Detail", 1);                          /* in the modern mode: the textures' surface-detail maps (mm2fix-maps), where there are any */
    g_detail_strength = (float)cfg_int("vkr", "DetailStrength", 100) / 100.0f;
    g_make_maps = cfg_int("vkr", "MakeMaps", 1);
    g_joints = (float)cfg_int("vkr", "Joints", 2) / 100.0f;             /* centimetres: depth of the joints between pavement slabs; 0 = flat */
    g_tyre_wear = (float)cfg_int("vkr", "TyreWear", 100) / 100.0f;      /* percent: wheel tracks along the lanes */
    g_puddles = (float)cfg_int("vkr", "Puddles", 100) / 100.0f;         /* percent: in rain, water gathers in tracks, joints and along kerbs */
    g_grass_depth = (float)cfg_int("vkr", "GrassDepth", 50) / 100.0f;  /* percent: grass blades with height near the camera */
    g_ground_on = cfg_int("vkr", "Ground", 1);  /* all of the ground's detail: grain, joints, wheel tracks, grass blades */
    g_plants_on = cfg_int("vkr", "Plants", 1);  /* wind in palms and trees, detail on trunks and leaves */
    g_wind = (float)cfg_int("vkr", "Wind", 100) / 100.0f;               /* percent: palms and trees sway */
    g_plant_detail = (float)cfg_int("vkr", "PlantDetail", 100) / 100.0f; /* percent: made-up detail on trunks and leaves */
    g_ground_detail = (float)cfg_int("vkr", "GroundDetail", 50) / 100.0f;  /* in the modern mode: fine grain on roads, pavements and grass */
    g_relief = (float)cfg_int("vkr", "Relief", 5) / 100.0f;              /* centimetres the marked windows sit back in the wall; 0 = flat. An experiment: off (research 58) */
    g_tail_strength = (float)cfg_int("vkr", "TailLights", 30) / 100.0f;
    g_siren_strength = (float)cfg_int("vkr", "SirenLights", 100) / 100.0f;
    g_small_lights = cfg_int("vkr", "SmallLights", 1);               /* with Lights: signals and tail lights colour what is near them */
    g_headlights = cfg_int("vkr", "Headlights", 1);                  /* with Lights: the cars' beams */
    g_refl = cfg_int("vkr", "Reflections", 1);                       /* in the modern mode */
    g_refl_strength = (float)cfg_int("vkr", "ReflectionStrength", 70) / 100.0f; /* percent */
    g_refl_show = cfg_int("vkr", "ReflShow", 0);
    g_keep_casters = cfg_int("vkr", "KeepCasters", 1);
    g_report_glows = cfg_int("vkr", "ReportGlows", 0);
    g_report_additive = cfg_int("vkr", "ReportAdditive", 0);
    g_report_car = cfg_int("vkr", "ReportCar", 0);
    g_hud_ours = cfg_int("vkr", "HudPieces", 1);
    g_report_siren = cfg_int("vkr", "ReportSiren", 0);
    g_siren_unseen = cfg_int("vkr", "SirenBehind", 1);
    g_traffic_unseen = cfg_int("vkr", "TrafficBehind", 1); /* research 78 */
    g_soft_beams = cfg_int("vkr", "SoftBeams", 1); /* research 80 */
    g_light_fade = cfg_int("vkr", "LightFade", 1); /* research 91 */
    g_dump_textures = cfg_int("vkr", "DumpTextures", 0); /* diagnostic: every texture to mm2fix-tex/ */
    g_test_key_always = cfg_int("vkr", "TestKeyAlways", 0);
    { int s = cfg_int("vkr", "TestStatsEvery", 0); if (s > 0) g_stats_every = (DWORD)s * 1000; } /* test aid: statistics every s seconds (default 10) */
    vkr_test_invalid(cfg_int("vkr", "TestInvalid", 0)); /* test aid: one invalid Vulkan call, so that the validation test knows the layer listens */
    vkr_cull(cfg_int("vkr", "Cull", 1)); /* research 74 */
    vkr_test_refuse(cfg_int("vkr", "TestRefuse", 0)); /* test aid, research 74 */
    if (cfg_int("vkr", "TestRetryEveryUse", 0)) g_tex_retry = 0;
    vkr_push_repeats(cfg_int("vkr", "PushRepeats", 0)); /* research 77 */
    vkr_test_twice(cfg_int("vkr", "TestTwice", 0)); /* test aid, research 76 */
    vkr_test_skip_city(cfg_int("vkr", "TestSkipCity", 0)); /* test aid, research 83 */
    g_batch_city = cfg_int("vkr", "BatchCity", 1); vkr_batch_city(g_batch_city); /* research 83 */
    g_motion_show = cfg_int("vkr", "MotionShow", 0); /* test view, research 84 */
    g_taa = cfg_int("vkr", "Taa", 0); g_taa_sharpen = (float)cfg_int("vkr", "TaaSharpen", 50) / 100.0f; /* enhanced options, research 86 */
    g_bloom = cfg_int("vkr", "Bloom", 0); g_bloom_strength = (float)cfg_int("vkr", "BloomStrength", 100) / 100.0f; /* enhanced options, research 87 */
    g_mblur = cfg_int("vkr", "MotionBlur", 0); g_mblur_strength = (float)cfg_int("vkr", "MotionBlurStrength", 50) / 100.0f;
    g_sky = cfg_int("vkr", "Sky", 0); g_sky_strength = (float)cfg_int("vkr", "SkyStrength", 100) / 100.0f; /* enhanced options, research 88 */
    g_fog = cfg_int("vkr", "Fog", 0); g_fog_strength = (float)cfg_int("vkr", "FogStrength", 100) / 100.0f; g_fog_low = (float)cfg_int("vkr", "FogLow", 0) / 100.0f; /* research 95 */
    g_vol = cfg_int("vkr", "Volumetric", 0); g_vol_strength = (float)cfg_int("vkr", "VolumetricStrength", 100) / 100.0f; g_vol_reach = (float)cfg_int("vkr", "VolumetricReach", VOL_REACH_DEFAULT) / 100.0f; /* research 96, 102 */
    g_flare = cfg_int("vkr", "Flare", 0); g_flare_strength = (float)cfg_int("vkr", "FlareStrength", 100) / 100.0f; /* research 97 */
    g_materials = cfg_int("vkr", "Materials", 0); g_material_shine = (float)cfg_int("vkr", "MaterialShine", 100) / 100.0f; /* enhanced option, research 89 */
    g_autoexp = cfg_int("vkr", "AutoExposure", 0); g_autoexp_strength = (float)cfg_int("vkr", "AutoExposureStrength", 70) / 100.0f;
    g_test_skip_capture = cfg_int("vkr", "TestSkipCityCapture", 0); /* test aid, research 83 */
    g_report_sources = cfg_int("vkr", "ReportSources", 0); /* diagnostic, research 83 */
    vkr_test_nan(cfg_int("vkr", "TestNaN", 0)); /* test aid: NaN and infinite colours shown magenta (research 74) */
    vkr_test_depth16(cfg_int("vkr", "TestDepth16", 0)); /* test aid: a 16-bit depth buffer as the game had (research 64) */
    vkr_test_fail(cfg_int("vkr", "TestFail", 0)); /* test aid: every n-th frame of the renderer fails on purpose */
    g_test_rename = cfg_int("vkr", "TestRename", 0); /* test aid: every texture's name is asked from the game in every frame */
    g_game_shine = cfg_int("vkr", "GameShine", 0);                   /* 1 = keep the game's own shine on cars beside our reflections */                     /* test view: the reflections alone */
    g_ao_show = cfg_int("vkr", "AoShow", 0);                         /* test view: the occlusion alone */
    g_ao = cfg_int("vkr", "AmbientOcclusion", 1);                    /* in the modern mode */
    g_ao_strength = (float)cfg_int("vkr", "AoStrength", 100) / 100.0f; /* percent */
    g_ao_radius = (float)cfg_int("vkr", "AoRadius", 120) / 100.0f;     /* centimetres */
    g_shadows = cfg_int("vkr", "Shadows", 1);                          /* in the modern mode */
    g_shadow_strength = (float)cfg_int("vkr", "ShadowStrength", 100) / 100.0f; /* percent */
    g_shadow_distance = (float)cfg_int("vkr", "ShadowDistance", 120);   /* metres from the camera */
    g_exposure = (float)cfg_int("vkr", "Exposure", 100) / 100.0f;   /* percent */
    g_glow_gain = (float)cfg_int("vkr", "GlowGain", 150) / 100.0f; /* percent */
}
