-- Pose, emotion, and look-at catalog for Photo Studio Pose.
-- Matches pose_manifest.json 1:1 (66 archive-verified clips across 11 categories)
-- plus the 23 native emotions from emotiontable.xml.

local M = {}

M.categories = {
    "Sitting",
    "Lying down",
    "Standing",
    "Kneeling & Crouch",
    "Leaning & Wall",
    "Combat Ready",
    "Weapons & Guard",
    "Mount & Riding",
    "Social & Gesture",
    "Action & Jump",
    "Dance & Misc",
}

-- 23 native emotion names from 0009/character/descriptors/emotiontable.xml <EmotionList>.
M.emotions = {
    "normal", "happy", "Embarrassed", "anger", "uneasy", "injury", "sadness",
    "normal_V1", "normal_V5", "smug", "arrogant", "calm", "boring", "CloseEye",
    "Crowd", "Crowd_Anger", "Crowd_Happy", "Crowd_Sadness", "Get_Hit", "Worry",
    "Fear", "Rage", "Attack",
}

M.look_modes = {
    "Off",
    "Eyes",
    "Head",
    "All",
}

-- 66 archive-verified poses from pose_manifest.json (0-based cat_idx / pose_idx match photo_pose_runtime).
M.poses = {
    {
        cat_idx = 0, pose_idx = 0, category = "Sitting",
        label = "Sitting crouch idle 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_sit_stand_idle_00.paa",
    },
    {
        cat_idx = 0, pose_idx = 1, category = "Sitting",
        label = "Meditation cross-legged", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_sit_std_meditation_ing_02.paa",
    },
    {
        cat_idx = 0, pose_idx = 2, category = "Sitting",
        label = "Armchair relaxed sit", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_adult_00_00_sit045_armchair_std_idle_ing_00.paa",
    },
    {
        cat_idx = 0, pose_idx = 3, category = "Sitting",
        label = "Sitting ledge waiting", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_sit_so_std_idle_waiting_ing_00.paa",
    },
    {
        cat_idx = 0, pose_idx = 4, category = "Sitting",
        label = "High ledge sit", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_sit_so_std_idle_highplace_ing_00.paa",
    },
    {
        cat_idx = 0, pose_idx = 5, category = "Sitting",
        label = "Ground casual sit", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_std_idle_ing_00.paa",
    },
    {
        cat_idx = 1, pose_idx = 0, category = "Lying down",
        label = "Supine ground rest 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_00.paa",
    },
    {
        cat_idx = 1, pose_idx = 1, category = "Lying down",
        label = "Supine ground rest 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_01.paa",
    },
    {
        cat_idx = 1, pose_idx = 2, category = "Lying down",
        label = "Supine ground rest 3", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_02.paa",
    },
    {
        cat_idx = 1, pose_idx = 3, category = "Lying down",
        label = "Sleeping on left side", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_bed_sleep_std_idle_ing_l_00.paa",
    },
    {
        cat_idx = 1, pose_idx = 4, category = "Lying down",
        label = "Sleeping on right side", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_bed_sleep_std_idle_ing_r_00.paa",
    },
    {
        cat_idx = 1, pose_idx = 5, category = "Lying down",
        label = "Relaxed lie back", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie_stand_idle_ing_00.paa",
    },
    {
        cat_idx = 2, pose_idx = 0, category = "Standing",
        label = "Normal stand idle 004", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_stand_idle_004.paa",
    },
    {
        cat_idx = 2, pose_idx = 1, category = "Standing",
        label = "Kliff relaxed stand", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_ing_00.paa",
    },
    {
        cat_idx = 2, pose_idx = 2, category = "Standing",
        label = "Kliff waiting stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_waiting_ing_00.paa",
    },
    {
        cat_idx = 2, pose_idx = 3, category = "Standing",
        label = "Checking map stand", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_viewmap_ing_00.paa",
    },
    {
        cat_idx = 2, pose_idx = 4, category = "Standing",
        label = "Heroic knowledge pose", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_std_knowledgeinfo_pose_00.paa",
    },
    {
        cat_idx = 2, pose_idx = 5, category = "Standing",
        label = "Warmup stretch stand", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_warmup_ing_00.paa",
    },
    {
        cat_idx = 3, pose_idx = 0, category = "Kneeling & Crouch",
        label = "One-knee kneel idle", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_1knee_std_idle_ing_00.paa",
    },
    {
        cat_idx = 3, pose_idx = 1, category = "Kneeling & Crouch",
        label = "Two-knee prayer 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_2knee_antum_pray1_ing_00.paa",
    },
    {
        cat_idx = 3, pose_idx = 2, category = "Kneeling & Crouch",
        label = "Two-knee prayer 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/02_mission/cd_phm_adult_00_00_2knee_antum_pray2_ing_00.paa",
    },
    {
        cat_idx = 3, pose_idx = 3, category = "Kneeling & Crouch",
        label = "Brazier kneeling pray", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_priest_sit000_stand_brazier_pray_ing_03.paa",
    },
    {
        cat_idx = 3, pose_idx = 4, category = "Kneeling & Crouch",
        label = "Sit prayer devotion", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_std_idle_prayer_ing_00.paa",
    },
    {
        cat_idx = 3, pose_idx = 5, category = "Kneeling & Crouch",
        label = "Fireside crouch rest", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_basic_00_00_nor_base_std_firepotrest_ing_00.paa",
    },
    {
        cat_idx = 4, pose_idx = 0, category = "Leaning & Wall",
        label = "Back lean against wall", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_adult_00_00_lean170b_std_idle_ing_00.paa",
    },
    {
        cat_idx = 4, pose_idx = 1, category = "Leaning & Wall",
        label = "Forward lean 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_lean115f_std_idle_ing_00.paa",
    },
    {
        cat_idx = 4, pose_idx = 2, category = "Leaning & Wall",
        label = "Forward lean 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_lean115f_std_idle_ing_01.paa",
    },
    {
        cat_idx = 4, pose_idx = 3, category = "Leaning & Wall",
        label = "Handrail grip lean", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_00_00_nor_base_std_handrails_grip_ing_00.paa",
    },
    {
        cat_idx = 4, pose_idx = 4, category = "Leaning & Wall",
        label = "Handrail relaxed lean", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_basic_00_00_nor_base_std_handrailresting_ing_00.paa",
    },
    {
        cat_idx = 4, pose_idx = 5, category = "Leaning & Wall",
        label = "Seated wall lean back", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lean170b_std_sit000_ing_00.paa",
    },
    {
        cat_idx = 5, pose_idx = 0, category = "Combat Ready",
        label = "Cold weather brace", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_cold_ing_00.paa",
    },
    {
        cat_idx = 5, pose_idx = 1, category = "Combat Ready",
        label = "Desert heat stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_desert_ing_00.paa",
    },
    {
        cat_idx = 5, pose_idx = 2, category = "Combat Ready",
        label = "High ledge lookout", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_highplace_ing_00.paa",
    },
    {
        cat_idx = 5, pose_idx = 3, category = "Combat Ready",
        label = "Night watch stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_night_ing_00.paa",
    },
    {
        cat_idx = 5, pose_idx = 4, category = "Combat Ready",
        label = "Hostile stand glare", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_stand_idle_hostility_ing_01.paa",
    },
    {
        cat_idx = 5, pose_idx = 5, category = "Combat Ready",
        label = "Unarmed ready stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_ing_01.paa",
    },
    {
        cat_idx = 6, pose_idx = 0, category = "Weapons & Guard",
        label = "Longsword ready stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_longsword_01_00_normal_stand_idle_001.paa",
    },
    {
        cat_idx = 6, pose_idx = 1, category = "Weapons & Guard",
        label = "Longsword shield guard", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_lswd_01_00_def_nor_guard_ing_00.paa",
    },
    {
        cat_idx = 6, pose_idx = 2, category = "Weapons & Guard",
        label = "Battleaxe idle stance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_battleaxe_01_01_normal_stand_idle_000.paa",
    },
    {
        cat_idx = 6, pose_idx = 3, category = "Weapons & Guard",
        label = "Bow drawn idle", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_bow_01_01_normal_stand_idle_000.paa",
    },
    {
        cat_idx = 6, pose_idx = 4, category = "Weapons & Guard",
        label = "Spear gatekeeper rest", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_spear_00_00_nor_std_gatekeep_idle_00.paa",
    },
    {
        cat_idx = 6, pose_idx = 5, category = "Weapons & Guard",
        label = "Spear shoulder rest", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_spear_00_00_nor_stand_rest_ing_04.paa",
    },
    {
        cat_idx = 7, pose_idx = 0, category = "Mount & Riding",
        label = "Horse saddle idle 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_00.paa",
    },
    {
        cat_idx = 7, pose_idx = 1, category = "Mount & Riding",
        label = "Horse saddle idle 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_01.paa",
    },
    {
        cat_idx = 7, pose_idx = 2, category = "Mount & Riding",
        label = "Horse saddle idle 3", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_02.paa",
    },
    {
        cat_idx = 7, pose_idx = 3, category = "Mount & Riding",
        label = "Mission ride idle 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/02_mission/cd_seq_10_horserideidle01_phm1_ing_00.paa",
    },
    {
        cat_idx = 7, pose_idx = 4, category = "Mount & Riding",
        label = "Battleboar mount idle", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/00_riding/cd_phm_rd_battleboar_00_00_nor_std_idle_00.paa",
    },
    {
        cat_idx = 7, pose_idx = 5, category = "Mount & Riding",
        label = "Canoe standing idle", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/00_riding/cd_canoe_00_00_nor_stand_idle_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 0, category = "Social & Gesture",
        label = "Cheer up salute", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_std_cheerup_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 1, category = "Social & Gesture",
        label = "Clapping applause", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_std_idle_clap_ing_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 2, category = "Social & Gesture",
        label = "Formal greeting bow", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_std_greeting_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 3, category = "Social & Gesture",
        label = "Drinking tankard", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_01_00_item_alcoho_nor_std_000_drink_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 4, category = "Social & Gesture",
        label = "Kneeling grief / cry", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_stand_cry_ing_00.paa",
    },
    {
        cat_idx = 8, pose_idx = 5, category = "Social & Gesture",
        label = "Shrine salute hold", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/02_mission/cd_seq_quest_shrine_salute_phm1_sttloop_00.paa",
    },
    {
        cat_idx = 9, pose_idx = 0, category = "Action & Jump",
        label = "Victory fist pump 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_std_victory_00.paa",
    },
    {
        cat_idx = 9, pose_idx = 1, category = "Action & Jump",
        label = "Victory fist pump 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_std_victory_01.paa",
    },
    {
        cat_idx = 9, pose_idx = 2, category = "Action & Jump",
        label = "Mid-air leap freeze", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_norl_stand_jump_ing_00.paa",
    },
    {
        cat_idx = 9, pose_idx = 3, category = "Action & Jump",
        label = "Airborne freefall pose", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_move_jump_fall_ing_00.paa",
    },
    {
        cat_idx = 9, pose_idx = 4, category = "Action & Jump",
        label = "Wall freeclimb grip", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_freeclimb_std_around_idle_1_00.paa",
    },
    {
        cat_idx = 9, pose_idx = 5, category = "Action & Jump",
        label = "Wolfhand magnetic jump", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_basic_00_00_air_std_magnetic_wolfhand_pull_jump_ing_00.paa",
    },
    {
        cat_idx = 10, pose_idx = 0, category = "Dance & Misc",
        label = "Surreal folk dance", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_move_dance_surreal_ing_01.paa",
    },
    {
        cat_idx = 10, pose_idx = 1, category = "Dance & Misc",
        label = "Festival dance 1", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/02_mission/cd_seq_enc_demenisdance_000_act2_phm1_ing_00.paa",
    },
    {
        cat_idx = 10, pose_idx = 2, category = "Dance & Misc",
        label = "Festival dance 2", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/02_mission/cd_ss00074_12_dance_00_2act_phm1_ing_00.paa",
    },
    {
        cat_idx = 10, pose_idx = 3, category = "Dance & Misc",
        label = "Playing war drum", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_item_drum_stand_idle_beat_ing_00.paa",
    },
    {
        cat_idx = 10, pose_idx = 4, category = "Dance & Misc",
        label = "Playing panpipe flute", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/cd_phm_00_00_item_panpipe_std_play_music_idle_00.paa",
    },
    {
        cat_idx = 10, pose_idx = 5, category = "Dance & Misc",
        label = "Dramatic crazy pray", verified = "archive",
        male_clip = "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_crazypray1_ing_00.paa",
    },
}

function M.find_pose(cat_idx, pose_idx)
    for i = 1, #M.poses do
        local p = M.poses[i]
        if p.cat_idx == cat_idx and p.pose_idx == pose_idx then
            return p, i
        end
    end
    return nil, nil
end

function M.poses_in_category(cat_idx)
    local out = {}
    for i = 1, #M.poses do
        local p = M.poses[i]
        if p.cat_idx == cat_idx then
            out[#out + 1] = p
        end
    end
    return out
end

function M.emotion_clip(emotion_name)
    local name = tostring(emotion_name or "normal")
    local lower = string.lower(name)
    if lower == "closeeye" then
        return "character/motion/1_pc/1_phm/99_facial/99_emotion/f_cd_phm_emo_closeeye_00_0001.paa"
    end
    return "character/motion/1_pc/1_phm/99_facial/99_emotion/f_cd_phm_emo_" .. lower .. "_00_0001_kliff.paa"
end

M.bone_names = {
    "Pelvis", "Spine", "Chest", "Neck", "Head",
    "L Clavicle", "L UpperArm", "L Forearm", "L Hand",
    "R Clavicle", "R UpperArm", "R Forearm", "R Hand",
    "L Thigh", "L Calf", "L Foot",
    "R Thigh", "R Calf", "R Foot",
}

M.bone_parents = {
    -1, 0, 1, 2, 3,
    2, 5, 6, 7,
    2, 9, 10, 11,
    0, 13, 14,
    0, 16, 17,
}

M.lr_pairs = { { 6, 10 }, { 7, 11 }, { 8, 12 }, { 9, 13 }, { 14, 17 }, { 15, 18 }, { 16, 19 } }
M.axis_locks = { "Auto (Ring)", "X Pitch", "Y Yaw", "Z Roll" }
M.custom_presets = { "Custom 1", "Custom 2", "Custom 3", "Custom 4", "Custom 5" }
M.aspect_labels = { "2.39:1 Scope", "2.00:1 Univisium", "1.85:1 Cinema", "16:10", "4:3 Pillarbox", "Custom" }
M.aspect_ratios = { 2.39, 2.00, 1.85, 1.60, 4.0 / 3.0, 0.0 }
M.time_labels = { "Dawn (06:00)", "Noon (12:00)", "Golden Hour (17:30)", "Dusk (19:30)", "Midnight (00:00)" }
M.time_hm = { { 6, 0 }, { 12, 0 }, { 17, 30 }, { 19, 30 }, { 0, 0 } }
M.weather_labels = { "Clear", "Partly Cloudy", "Overcast", "Dense Fog", "Light Rain", "Storm", "Snow" }
M.weather_presets = {
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.20, cloudiness = 0.05, wind_direction = 90,  wind_speed = 2,  fog = 0.0,  cloud_density = 0.04, cloud_alpha = 0.06, sun_brightness = 1.0 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.40, cloudiness = 0.45, wind_direction = 100, wind_speed = 5,  fog = 0.06, cloud_density = 0.42, cloud_alpha = 0.68, sun_brightness = 0.90 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.05, humidity = 0.72, cloudiness = 0.95, wind_direction = 120, wind_speed = 7,  fog = 0.28, cloud_density = 0.80, cloud_alpha = 0.94, sun_brightness = 0.56 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.96, cloudiness = 0.65, wind_direction = 90,  wind_speed = 3,  fog = 0.92, cloud_density = 0.60, cloud_alpha = 0.80, sun_brightness = 0.58 },
    { rain = 0.45, snow = 0.0, precipitation = 0.45, humidity = 0.82, cloudiness = 0.82, wind_direction = 150, wind_speed = 10, fog = 0.35, cloud_density = 0.72, cloud_alpha = 0.88, sun_brightness = 0.50 },
    { rain = 1.0,  snow = 0.0, precipitation = 1.0,  humidity = 0.95, cloudiness = 1.0,  wind_direction = 225, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0,  sun_brightness = 0.36 },
    { rain = 0.0,  snow = 0.9, precipitation = 0.9,  humidity = 0.85, cloudiness = 0.92, wind_direction = 0,   wind_speed = 11, fog = 0.40, cloud_density = 0.80, cloud_alpha = 0.92, sun_brightness = 0.55 },
}

M.wind_presets = {
    calm =   { freeze = false, wind_ov = true,  dir = 90.0,  speed = 1.5,  lift = 0.0,  world_scale = 0.4, grav_ov = false, grav_scale = 1.0 },
    heroic = { freeze = false, wind_ov = true,  dir = 215.0, speed = 22.0, lift = 3.5,  world_scale = 2.0, grav_ov = false, grav_scale = 1.0 },
    zerog =  { freeze = false, wind_ov = true,  dir = 180.0, speed = 6.0,  lift = 4.0,  world_scale = 1.0, grav_ov = true,  grav_scale = -0.15 },
    freeze = { freeze = true,  wind_ov = false, dir = 90.0,  speed = 0.0,  lift = 0.0,  world_scale = 1.0, grav_ov = false, grav_scale = 1.0 },
}

function M.load_json(fs, json, path)
    if not (fs and fs.exists and fs.read and json and json.decode) then return nil end
    local eok, ex = pcall(fs.exists, path)
    if not eok or not ex then return nil end
    local rok, raw = pcall(fs.read, path)
    if not rok or type(raw) ~= "string" then return nil end
    local dok, tbl = pcall(json.decode, raw)
    return (dok and type(tbl) == "table") and tbl or nil
end

function M.save_json(fs, json, path, tbl)
    if not (fs and fs.write and json and json.encode) then return false, "json/fs unavailable" end
    local eok, raw = pcall(json.encode, tbl)
    if not eok then return false, tostring(raw) end
    local wok, err = pcall(fs.write, path, raw)
    return wok, err
end

function M.trim_ws(s)
    if type(s) ~= "string" then return "" end
    local i, j = 1, #s
    while i <= j do
        local c = string.sub(s, i, i)
        if c == " " or c == "\t" or c == "\r" then i = i + 1 else break end
    end
    while j >= i do
        local c = string.sub(s, j, j)
        if c == " " or c == "\t" or c == "\r" then j = j - 1 else break end
    end
    if i > j then return "" end
    return string.sub(s, i, j)
end

function M.point_to_seg_dist(px, py, x1, y1, x2, y2)
    local dx, dy = x2 - x1, y2 - y1
    local len2 = dx * dx + dy * dy
    if len2 < 1e-5 then
        local ex, ey = px - x1, py - y1
        return math.sqrt(ex * ex + ey * ey)
    end
    local t = ((px - x1) * dx + (py - y1) * dy) / len2
    if t < 0.0 then t = 0.0 elseif t > 1.0 then t = 1.0 end
    local rx, ry = px - (x1 + t * dx), py - (y1 + t * dy)
    return math.sqrt(rx * rx + ry * ry)
end

function M.apply_custom_bones(p, root_off, bones, clamp_fn, r1_fn, r2_fn)
    if type(p.root_off) == "table" then
        root_off[1] = r2_fn(clamp_fn(tonumber(p.root_off[1]) or 0, -1.5, 1.5))
        root_off[2] = r2_fn(clamp_fn(tonumber(p.root_off[2]) or 0, -1.0, 1.0))
        root_off[3] = r2_fn(clamp_fn(tonumber(p.root_off[3]) or 0, -1.5, 1.5))
    end
    if type(p.bones) == "table" then
        for i = 1, 19 do
            local bi = p.bones[i]
            if type(bi) == "table" then
                bones[i] = {
                    r1_fn(clamp_fn(tonumber(bi[1]) or 0, -180, 180)),
                    r1_fn(clamp_fn(tonumber(bi[2]) or 0, -180, 180)),
                    r1_fn(clamp_fn(tonumber(bi[3]) or 0, -180, 180)),
                }
            end
        end
    end
end

local function read_fs_text(fs, path)
    if not (fs and fs.exists and fs.read) then return nil end
    local ok_e, ex = pcall(fs.exists, path)
    if not ok_e or not ex then return nil end
    local ok_r, raw = pcall(fs.read, path)
    return (ok_r and type(raw) == "string") and raw or nil
end

local function each_tsv_row(raw, fn)
    local pos, len = 1, #raw
    while pos <= len do
        local chunk = string.sub(raw, pos, math.min(len, pos + 3999))
        local at_eof = (pos + #chunk - 1 >= len)
        local cpos, clen = 1, #chunk
        local parsed_any = false
        while cpos <= clen do
            local nl = string.find(chunk, "\n", cpos, true)
            if not nl and not at_eof then break end
            parsed_any = true
            local s = M.trim_ws(nl and string.sub(chunk, cpos, nl - 1) or string.sub(chunk, cpos))
            cpos = nl and (nl + 1) or (clen + 1)
            if s ~= "" then
                local t1 = string.find(s, "\t", 1, true)
                local t2 = t1 and string.find(s, "\t", t1 + 1, true) or nil
                if t1 and t2 then
                    fn(
                        M.trim_ws(string.sub(s, 1, t1 - 1)),
                        M.trim_ws(string.sub(s, t1 + 1, t2 - 1)),
                        M.trim_ws(string.sub(s, t2 + 1))
                    )
                end
            end
        end
        if at_eof or not parsed_any then break end
        pos = pos + cpos - 1
    end
end

-- Archive packs contain thousands of generated English labels. Translate the
-- reusable action and direction tags once per language, then format just the
-- active pack. The stable row number separates variants of the same action.
local archive_categories = {
    ["Greetings"] = 1,
    ["Kliff Ambient Idles"] = 2,
    ["Kliff Signature"] = 3,
    ["Social & Gestures"] = 4,
    ["Chair & Bench"] = 5,
    ["Ground & Meditation"] = 6,
    ["Lying & Sleep"] = 7,
    ["Sitting & Resting"] = 8,
    ["Leaning & Wall"] = 9,
    ["Lookout & Alert"] = 10,
    ["Standing Idles"] = 11,
    ["Torch & Lantern"] = 12,
    ["Cheer & Applause"] = 13,
    ["Dance"] = 14,
    ["Music & Instruments"] = 15,
    ["Tavern & Drink"] = 16,
    ["Dual Swords"] = 17,
    ["One-Hand Sword"] = 18,
    ["Sword & Shield"] = 19,
    ["Battleaxe & Dual Axe"] = 20,
    ["Greathammer"] = 21,
    ["Long Flail"] = 22,
    ["Longsword"] = 23,
    ["Pike"] = 24,
    ["Spear Combat"] = 25,
    ["Spear Stance"] = 26,
    ["Bow Aim & Stance"] = 27,
    ["Bow Attack"] = 28,
    ["Musket & Rifle"] = 29,
    ["Fist Stance"] = 30,
    ["Fist Strikes"] = 31,
    ["Grapple & Finishers"] = 32,
    ["Abyss & Wolfhand"] = 33,
    ["Arcane & Effects"] = 34,
    ["Ordnance & Fire"] = 35,
    ["Siege & Firepower"] = 36,
    ["Special Skills"] = 37,
    ["Aerial Mount"] = 38,
    ["Mounted Combat"] = 39,
    ["Riding & Mounts"] = 40,
    ["Watercraft & Sea"] = 41,
    ["Climbing"] = 42,
    ["Evasion & Traversal"] = 43,
    ["Gliding"] = 44,
    ["Parkour & Vaults"] = 45,
    ["Swimming & Diving"] = 46,
    ["Crafting & Gathering"] = 47,
    ["NPC Daily Life"] = 48,
    ["Props & Study"] = 49,
    ["Town & Merchant"] = 50,
    ["Cutscene Dialogue"] = 51,
    ["Kliff Story Scenes"] = 52,
    ["Quest & Story"] = 53,
    ["World Encounters"] = 54,
}
local actions = {
    "salute", "cheer", "dance", "sing", "drink", "drunk", "pray", "read",
    "fish", "feed", "climb", "swim", "dive", "glide", "fly", "ride",
    "leap", "jump", "roll", "flip", "deflect", "punch", "kick", "grab",
    "throw", "shoot", "aim", "guard", "thrust", "attack", "fall", "rest",
    "sleep", "kneel", "stand", "lie", "sit", "lean", "wave", "greet",
    "talk", "listen", "laugh", "cry", "cough", "anger", "fear", "hurt",
    "surprise", "look", "alert", "work", "run", "walk", "turn", "evade",
    "push", "idle",
}
local aliases = {
    hello = "greet", cheerup = "cheer", fishing = "fish", reading = "read", applause = "cheer",
    walking = "walk", walkfast = "walk", runfast = "run", gliding = "glide", underwater = "dive",
    talkstart = "talk", converse = "talk", dialogue = "talk", seated = "sit", lying = "lie",
    angry = "anger", scary = "fear", panic = "fear", injury = "hurt", injuryleg = "hurt",
    dam = "hurt", hit = "hurt", doze = "sleep", avoid = "evade", sidestep = "evade",
    headlock = "grab", turnl = "turn", turnr = "turn", overlook = "look", repair = "work",
    collect = "work", mounted = "ride",
}
local directions = { l = "left", r = "right", f = "forward", b = "back", up = "up", down = "down", left = "left", right = "right" }
local tags, categories, translator

local function numbered_labels(T, prefix, count)
    local keys = {}
    for i = 1, count do keys[i] = prefix .. i end
    return T.list(keys)
end

function M.set_translator(T)
    translator = T
    local labels = numbered_labels(T, "pose.", #M.poses)
    for i, p in ipairs(M.poses) do
        p.label = labels[i]
        p.category = T("cat." .. p.cat_idx)
    end
    tags, categories = nil, nil
    if not T.language or T.language() == "ENG" then return end
    tags, categories = {}, {}
    for sub, id in pairs(archive_categories) do categories[sub] = T("sub." .. id) end
    for _, action in ipairs(actions) do tags[action] = T("act." .. action) end
    for _, dir in pairs(directions) do tags[dir] = T("act." .. dir) end
    for _, phase in ipairs({ "start", "end", "loop" }) do tags[phase] = T("act." .. phase) end
end

local function archive_label(label, category, row)
    local action, dir, phase
    for part in label:lower():gmatch("%a+") do
        local word = aliases[part] or part
        if directions[word] then dir = directions[word]
        elseif word == "start" or word == "end" or word == "loop" then phase = word
        elseif tags[word] and (not action or (word ~= "idle" and word ~= "stand" and word ~= "walk")) then
            action = word
        end
    end
    local text = tags[action] or category
    if dir then text = text .. " · " .. tags[dir] end
    if phase then text = text .. " · " .. tags[phase] end
    return string.format("%s  %03d", M.trim_utf8(text, 120), row)
end

local function pack_name(id, name, count)
    if translator then name = translator("pack." .. id, name) end
    return name .. " (" .. count .. ")"
end

function M.load_pack_manifest(fs)
    local packs = { { id = "curated", name = pack_name("curated", "Curated Favorites", #M.poses), count = #M.poses } }
    local raw = read_fs_text(fs, "catalogs/manifest.tsv")
    if not raw then return packs end
    each_tsv_row(raw, function(pid, dname, cnt_s)
        local cnt = math.max(0, math.floor(tonumber(cnt_s) or 0))
        if pid ~= "" and dname ~= "" then
            packs[#packs + 1] = { id = pid, name = pack_name(pid, dname, cnt), count = cnt }
        end
    end)
    return packs
end

function M.load_pack_entries(fs, pack_id)
    if pack_id == "curated" or type(pack_id) ~= "string" then return M.poses end
    local raw = read_fs_text(fs, "catalogs/" .. pack_id .. ".tsv")
    if not raw then return {} end
    local out = {}
    each_tsv_row(raw, function(sub, lbl, rel)
        if lbl ~= "" and rel ~= "" then
            sub = M.trim_utf8(categories and categories[sub] or sub, 63)
            lbl = tags and archive_label(lbl, sub, #out + 1) or M.trim_utf8(lbl, 127)
            out[#out + 1] = {
                cat_idx = 0, pose_idx = 0,
                category = sub, label = lbl,
                male_clip = "character/motion/1_pc/1_phm/" .. rel,
            }
        end
    end)
    return out
end

function M.build_listbox_items(entries, fallback_cat_idx, fallback_pose_idx)
    local items, sel = {}, (#entries > 0) and 1 or 0
    for i = 1, #entries do
        local p = entries[i]
        items[i] = { label = p.label, category = p.category or "" }
        if fallback_cat_idx ~= nil and p.cat_idx == fallback_cat_idx and p.pose_idx == fallback_pose_idx then
            sel = i
        end
    end
    return { items = items, selected_idx = sel }
end

function M.capture_custom_slot(st, entry, root_off, bones)
    local bc = {}
    for i = 1, 19 do bc[i] = { bones[i][1], bones[i][2], bones[i][3] } end
    return {
        cat_idx = st.cat_idx, pose_idx = st.pose_idx, clip_path = entry and entry.male_clip or "",
        expr_idx = st.expr_idx, look_idx = st.look_idx, look_strength = st.look_strength,
        yaw_deg = st.yaw_deg, offset_x = st.offset_x, offset_z = st.offset_z,
        pose_paused = st.pose_paused, scrub_norm = st.scrub_norm,
        root_off = { root_off[1], root_off[2], root_off[3] }, bones = bc,
    }
end

function M.apply_custom_slot(p, st, root_off, bones, clamp_fn, r1_fn, r2_fn)
    st.cat_idx = math.floor(clamp_fn(tonumber(p.cat_idx) or 0, 0, #M.categories - 1))
    st.pose_idx = math.max(0, math.floor(tonumber(p.pose_idx) or 0))
    st.expr_idx = math.floor(clamp_fn(tonumber(p.expr_idx) or 0, 0, #M.emotions - 1))
    st.look_idx = math.floor(clamp_fn(tonumber(p.look_idx) or 0, 0, #M.look_modes - 1))
    st.look_strength = clamp_fn(tonumber(p.look_strength) or 1.0, 0.0, 1.0)
    st.yaw_deg = r1_fn(clamp_fn(tonumber(p.yaw_deg) or 0.0, -180.0, 180.0))
    st.offset_x = r2_fn(clamp_fn(tonumber(p.offset_x) or 0.0, -4.0, 4.0))
    st.offset_z = r2_fn(clamp_fn(tonumber(p.offset_z) or 0.0, -4.0, 4.0))
    st.pose_active = true
    st.pose_paused = (p.pose_paused == true)
    st.scrub_norm = clamp_fn(tonumber(p.scrub_norm) or 0.0, 0.0, 1.0)
    st.clip_path = (type(p.clip_path) == "string") and p.clip_path or ""
    M.apply_custom_bones(p, root_off, bones, clamp_fn, r1_fn, r2_fn)
end

function M.make_bookmark(pose, fov_active, fov_deg, roll_deg, dof_ov, dof_en, dof_f, dof_fl, dof_ap, dof_bk)
    return {
        set = true, x = pose.x, y = pose.y, z = pose.z,
        forward = pose.fwd_x and pose.fwd_y and pose.fwd_z and { x = pose.fwd_x, y = pose.fwd_y, z = pose.fwd_z } or nil,
        fov = fov_active and fov_deg or (pose.fov > 1 and pose.fov or fov_deg), roll = roll_deg,
        dof_ov = dof_ov, dof_en = dof_en, dof_focus = dof_f, dof_focal = dof_fl, dof_aperture = dof_ap, dof_bokeh = dof_bk,
    }
end

function M.trim_utf8(text, max_bytes)
    local lim = (type(max_bytes) == "number" and max_bytes >= 8) and math.floor(max_bytes) or 127
    local s = tostring(text or ""):gsub("%z", " ")
    if #s <= lim then return s end
    local cut = lim - 3
    while cut > 0 do
        local b = string.byte(s, cut + 1)
        if not b or b < 128 or b >= 192 then break end
        cut = cut - 1
    end
    return string.sub(s, 1, cut) .. "..."
end

function M.build_locale_caches(T)
    local bks = {}
    for i = 0, 18 do bks[i + 1] = "bone." .. i end
    return {
        emotions = numbered_labels(T, "emotion.", #M.emotions),
        drag_hint = T("drag.free"),
        cats = T.list({ "cat.0", "cat.1", "cat.2", "cat.3", "cat.4", "cat.5", "cat.6", "cat.7", "cat.8", "cat.9", "cat.10" }),
        looks = T.list({ "look.0", "look.1", "look.2", "look.3" }),
        aspects = T.list({ "asp.scope", "asp.uni", "asp.cin", "asp.16_10", "asp.4_3", "asp.cust" }),
        bones = T.list(bks),
        cmodes = T.list({ "cm.0", "cm.1" }),
        axes = T.list({ "ax.0", "ax.1", "ax.2", "ax.3" }),
        slots = T.list({ "slot.1", "slot.2", "slot.3" }),
    }
end

function M.apply_scene_pose_fields(p_src, st, has_cat_root, clamp_fn, r1_fn, r2_fn)
    if type(p_src.cat_idx) == "number" then st.cat_idx = math.floor(clamp_fn(p_src.cat_idx, 0, #M.categories - 1)) end
    if type(p_src.pose_idx) == "number" then st.pose_idx = math.max(0, math.floor(p_src.pose_idx)) end
    if type(p_src.clip_path) == "string" then st.clip_path = p_src.clip_path end
    if type(p_src.pose_active) == "boolean" then st.pose_active = p_src.pose_active elseif has_cat_root then st.pose_active = true end
    if type(p_src.pose_paused) == "boolean" then st.pose_paused = p_src.pose_paused end
    if type(p_src.pose_speed) == "number" then st.pose_speed = r2_fn(clamp_fn(p_src.pose_speed, 0, 2)) end
    local scrubbed = false
    if type(p_src.scrub_norm) == "number" then
        st.scrub_norm = clamp_fn(p_src.scrub_norm, 0, 1); scrubbed = true
    end
    if type(p_src.expr_idx) == "number" then st.expr_idx = math.floor(clamp_fn(p_src.expr_idx, 0, #M.emotions - 1)) end
    if type(p_src.look_idx) == "number" then st.look_idx = math.floor(clamp_fn(p_src.look_idx, 0, #M.look_modes - 1)) end
    if type(p_src.look_strength) == "number" then st.look_strength = r2_fn(clamp_fn(p_src.look_strength, 0, 1)) end
    if type(p_src.hide_idle_props) == "boolean" then st.hide_idle_props = p_src.hide_idle_props end
    if type(p_src.yaw_deg) == "number" then st.yaw_deg = r1_fn(clamp_fn(p_src.yaw_deg, -180, 180)) end
    if type(p_src.offset_x) == "number" then st.offset_x = r2_fn(clamp_fn(p_src.offset_x, -4, 4)) end
    if type(p_src.offset_z) == "number" then st.offset_z = r2_fn(clamp_fn(p_src.offset_z, -4, 4)) end
    return scrubbed
end

return M
