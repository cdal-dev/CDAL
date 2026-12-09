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

-- 66 archive-verified poses from pose_manifest.json (0-based cat_idx / pose_idx match PhotoPoseBridge).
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

function M.parse_ini_section(text, target_section)
    if type(text) ~= "string" then return nil end
    local out, in_sec, pos, len = {}, false, 1, #text
    while pos <= len do
        local nl = string.find(text, "\n", pos, true)
        local line = M.trim_ws(nl and string.sub(text, pos, nl - 1) or string.sub(text, pos))
        pos = nl and (nl + 1) or (len + 1)
        if line ~= "" and string.sub(line, 1, 1) ~= ";" and string.sub(line, 1, 1) ~= "#" then
            if string.sub(line, 1, 1) == "[" and string.sub(line, -1) == "]" then
                in_sec = (string.sub(line, 2, -2) == target_section)
            elseif in_sec then
                local eq = string.find(line, "=", 1, true)
                if eq then
                    local k = M.trim_ws(string.sub(line, 1, eq - 1))
                    local v = M.trim_ws(string.sub(line, eq + 1))
                    if k ~= "" then out[k] = v end
                end
            end
        end
    end
    return out
end

function M.parse_vec3(str)
    if type(str) ~= "string" then return nil end
    local c1 = string.find(str, ",", 1, true)
    if not c1 then return nil end
    local c2 = string.find(str, ",", c1 + 1, true)
    if not c2 then return nil end
    local x = tonumber(M.trim_ws(string.sub(str, 1, c1 - 1)))
    local y = tonumber(M.trim_ws(string.sub(str, c1 + 1, c2 - 1)))
    local z = tonumber(M.trim_ws(string.sub(str, c2 + 1)))
    if not (x and y and z) then return nil end
    return { x, y, z }
end

function M.vec3_norm(v)
    local l = math.sqrt(v[1] * v[1] + v[2] * v[2] + v[3] * v[3])
    if l < 1e-6 then return { 1, 0, 0 } end
    return { v[1] / l, v[2] / l, v[3] / l }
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

function M.format_lua_sync_ini(s)
    local lines = {
        "[PhotoPoseSync]",
        "CategoryIdx=" .. tostring(s.cat_idx),
        "PoseIdx=" .. tostring(s.pose_idx),
        "ClipPath=" .. tostring(s.clip_path or ""),
        "ExpressionIdx=" .. tostring(s.expr_idx),
        "LookAtIdx=" .. tostring(s.look_idx),
        string.format("LookAtStrength=%.2f", s.look_strength),
        string.format("YawDeg=%.1f", s.yaw_deg),
        string.format("OffsetX=%.2f", s.offset_x),
        string.format("OffsetZ=%.2f", s.offset_z),
        "PoseActive=" .. (s.pose_active and "1" or "0"),
        "PosePaused=" .. (s.pose_paused and "1" or "0"),
        "PoseStopSeq=" .. tostring(s.pose_stop_seq),
        "PoseCmdSeq=" .. tostring(s.pose_cmd_seq or 0),
        string.format("PoseSpeed=%.2f", s.pose_speed),
        string.format("PoseScrubNorm=%.4f", s.scrub_norm),
        "PoseScrubSeq=" .. tostring(s.scrub_seq),
        "HideIdleProps=" .. (s.hide_idle_props and "1" or "0"),
        "ClearPropsSeq=" .. tostring(s.clear_props_seq),
        "WorldSpeedActive=" .. (s.world_speed_active and "1" or "0"),
        string.format("WorldSpeed=%.2f", s.world_speed),
        "WorldFrozen=" .. (s.world_frozen and "1" or "0"),
        "ClothFreeze=" .. (s.cloth_freeze and "1" or "0"),
        "ClothGravityOverride=" .. (s.cloth_grav_ov and "1" or "0"),
        string.format("ClothGravityScale=%.2f", s.cloth_grav_scale),
        "ClothWindOverride=" .. (s.cloth_wind_ov and "1" or "0"),
        string.format("ClothWindDirDeg=%.1f", s.cloth_wind_dir),
        string.format("ClothWindSpeed=%.1f", s.cloth_wind_speed),
        string.format("ClothWindLift=%.1f", s.cloth_wind_lift),
        "ClothResetSeq=" .. tostring(s.cloth_reset_seq),
        "SessionId=" .. tostring(s.session_id),
        "Seq=" .. tostring(s.seq),
    }
    return table.concat(lines, "\n") .. "\n"
end

function M.format_lua_bones_ini(gizmo_visible, selected_idx, root_off, bones, seq, anat_limits, ik_targets)
    local edited = (math.abs(root_off[1]) > 1e-4 or math.abs(root_off[2]) > 1e-4 or math.abs(root_off[3]) > 1e-4)
    if not edited then
        for i = 1, 19 do
            local b = bones[i]
            if math.abs(b[1]) > 0.01 or math.abs(b[2]) > 0.01 or math.abs(b[3]) > 0.01 then edited = true; break end
        end
    end
    if not edited and ik_targets then
        for c = 0, 4 do
            if ik_targets[c] and ik_targets[c].active then edited = true; break end
        end
    end
    local lines = {
        "[BoneGizmo]",
        "GizmoActive=" .. ((gizmo_visible or edited) and "1" or "0"),
        "SelectedSlot=" .. tostring(selected_idx - 1),
        "AnatomicalLimits=" .. ((anat_limits == false) and "0" or "1"),
        string.format("RootOffX=%.3f", root_off[1]),
        string.format("RootOffY=%.3f", root_off[2]),
        string.format("RootOffZ=%.3f", root_off[3]),
    }
    for i = 1, 19 do
        local b = bones[i]
        lines[#lines + 1] = string.format("B%d=%.2f,%.2f,%.2f", i - 1, b[1], b[2], b[3])
    end
    if ik_targets then
        for c = 0, 4 do
            local ik = ik_targets[c]
            if ik and ik.active and ik.pos then
                lines[#lines + 1] = string.format("IK%d=1,%.3f,%.3f,%.3f", c, ik.pos[1], ik.pos[2], ik.pos[3])
            else
                lines[#lines + 1] = string.format("IK%d=0,0.000,0.000,0.000", c)
            end
        end
    end
    lines[#lines + 1] = "Seq=" .. tostring(seq)
    return table.concat(lines, "\n") .. "\n"
end

function M.parse_bridge_bones_into(raw, cur_seq, cur_resolved, bone_pos, sel_axes)
    local ini = M.parse_ini_section(raw, "BoneWorld")
    if not ini then return cur_seq, cur_resolved, false end
    local ns = math.max(0, math.floor(tonumber(ini.Seq) or 0))
    if ns == cur_seq and cur_resolved > 0 then return cur_seq, cur_resolved, false end
    local rc = math.floor(tonumber(ini.ResolvedCount) or 0)
    if rc < 0 then rc = 0 elseif rc > 19 then rc = 19 end
    for i = 1, 19 do
        local v = M.parse_vec3(ini["P" .. tostring(i - 1)])
        if v then bone_pos[i] = v end
    end
    local ax = M.parse_vec3(ini.SelAxisX)
    local ay = M.parse_vec3(ini.SelAxisY)
    local az = M.parse_vec3(ini.SelAxisZ)
    if ax then sel_axes[1] = M.vec3_norm(ax) end
    if ay then sel_axes[2] = M.vec3_norm(ay) end
    if az then sel_axes[3] = M.vec3_norm(az) end
    return ns, rc, (rc ~= cur_resolved)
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

function M.load_pack_manifest(fs)
    local packs = { { id = "curated", name = "Curated Favorites (" .. tostring(#M.poses) .. ")", count = #M.poses } }
    local raw = read_fs_text(fs, "catalogs/manifest.tsv")
    if not raw then return packs end
    each_tsv_row(raw, function(pid, dname, cnt_s)
        local cnt = math.max(0, math.floor(tonumber(cnt_s) or 0))
        if pid ~= "" and dname ~= "" then
            packs[#packs + 1] = { id = pid, name = dname .. " (" .. tostring(cnt) .. ")", count = cnt }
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
            if #sub > 63 then sub = string.sub(sub, 1, 63) end
            if #lbl > 127 then lbl = string.sub(lbl, 1, 127) end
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

function M.apply_bridge_event_ini(ini, st, clamp_fn, r1_fn, r2_fn)
    local wc, changed = false, false
    local nc = math.floor(clamp_fn(tonumber(ini.CategoryIdx) or st.cat_idx, 0, #M.categories - 1))
    if nc ~= st.cat_idx then st.cat_idx = nc; wc = true end
    local np = math.max(0, math.floor(tonumber(ini.PoseIdx) or st.pose_idx))
    if np ~= st.pose_idx then st.pose_idx = np; wc = true end
    local ne = math.floor(clamp_fn(tonumber(ini.ExpressionIdx) or st.expr_idx, 0, #M.emotions - 1))
    if ne ~= st.expr_idx then st.expr_idx = ne; wc = true end
    local nl = math.floor(clamp_fn(tonumber(ini.LookAtIdx) or st.look_idx, 0, #M.look_modes - 1))
    if nl ~= st.look_idx then st.look_idx = nl; wc = true end
    local ny = r1_fn(clamp_fn(tonumber(ini.YawDeg) or st.yaw_deg, -180.0, 180.0))
    if math.abs(ny - st.yaw_deg) > 0.05 then st.yaw_deg = ny; wc = true end
    local nx = r2_fn(clamp_fn(tonumber(ini.OffsetX) or st.offset_x, -4.0, 4.0))
    if math.abs(nx - st.offset_x) > 0.005 then st.offset_x = nx; changed = true end
    local nz = r2_fn(clamp_fn(tonumber(ini.OffsetZ) or st.offset_z, -4.0, 4.0))
    if math.abs(nz - st.offset_z) > 0.005 then st.offset_z = nz; changed = true end
    local npa = (tonumber(ini.PoseActive) or 0) ~= 0
    if npa ~= st.pose_active then st.pose_active = npa; changed = true end
    local npp = (tonumber(ini.PosePaused) or 0) ~= 0
    if npp ~= st.pose_paused then st.pose_paused = npp; wc = true end
    local nss = math.max(0, math.floor(tonumber(ini.PoseStopSeq) or st.pose_stop_seq))
    if nss > st.pose_stop_seq then st.pose_stop_seq = nss; changed = true end
    return wc, changed
end

function M.apply_bus_payload(pl, st, clamp_fn, r1_fn, r2_fn)
    local changed = false
    if type(pl.category_idx) == "number" then local v = math.floor(clamp_fn(pl.category_idx, 0, #M.categories - 1)); if v ~= st.cat_idx then st.cat_idx = v; changed = true end end
    if type(pl.pose_idx) == "number" then local v = math.max(0, math.floor(pl.pose_idx)); if v ~= st.pose_idx then st.pose_idx = v; changed = true end end
    if type(pl.expression_idx) == "number" then local v = math.floor(clamp_fn(pl.expression_idx, 0, #M.emotions - 1)); if v ~= st.expr_idx then st.expr_idx = v; changed = true end end
    if type(pl.look_at_idx) == "number" then local v = math.floor(clamp_fn(pl.look_at_idx, 0, #M.look_modes - 1)); if v ~= st.look_idx then st.look_idx = v; changed = true end end
    if type(pl.look_at_strength) == "number" then local v = r2_fn(clamp_fn(pl.look_at_strength, 0.0, 1.0)); if v ~= st.look_strength then st.look_strength = v; changed = true end end
    if type(pl.yaw_deg) == "number" then local v = r1_fn(clamp_fn(pl.yaw_deg, -180.0, 180.0)); if v ~= st.yaw_deg then st.yaw_deg = v; changed = true end end
    if type(pl.offset_x) == "number" then local v = r2_fn(clamp_fn(pl.offset_x, -4.0, 4.0)); if v ~= st.offset_x then st.offset_x = v; changed = true end end
    if type(pl.offset_z) == "number" then local v = r2_fn(clamp_fn(pl.offset_z, -4.0, 4.0)); if v ~= st.offset_z then st.offset_z = v; changed = true end end
    if type(pl.bridge_ready) == "boolean" then st.bridge_ready = pl.bridge_ready end
    if type(pl.photo_mode_active) == "boolean" then st.photo_active = pl.photo_mode_active end
    if type(pl.pose_active) == "boolean" and pl.pose_active ~= st.pose_active then st.pose_active = pl.pose_active; changed = true end
    if type(pl.pose_paused) == "boolean" and pl.pose_paused ~= st.pose_paused then st.pose_paused = pl.pose_paused; changed = true end
    if type(pl.pose_stop_seq) == "number" then local v = math.max(0, math.floor(pl.pose_stop_seq)); if v > st.pose_stop_seq then st.pose_stop_seq = v end end
    return changed
end

function M.build_bus_payload(st, entry, cl)
    return {
        category_idx = st.cat_idx, pose_idx = st.pose_idx,
        category_name = M.categories[st.cat_idx + 1] or "",
        pose_name = entry and entry.label or "", clip_path = entry and entry.male_clip or "",
        expression_idx = st.expr_idx, expression_name = M.emotions[st.expr_idx + 1] or "normal",
        look_at_idx = st.look_idx, look_at_name = M.look_modes[st.look_idx + 1] or "Off",
        look_at_strength = st.look_strength, yaw_deg = st.yaw_deg, offset_x = st.offset_x, offset_z = st.offset_z,
        photo_mode_active = st.photo_active, bridge_ready = st.bridge_ready,
        pose_active = st.pose_active, pose_paused = st.pose_paused, pose_stop_seq = st.pose_stop_seq,
        pose_speed = st.pose_speed, pose_scrub_norm = st.scrub_norm, pose_scrub_seq = st.scrub_seq,
        hide_idle_props = st.hide_idle_props, clear_props_seq = st.clear_props_seq,
        world_speed_active = st.ws_active, world_speed = st.ws, world_frozen = st.wf,
        cloth_freeze = cl.freeze, cloth_wind_override = cl.wind_ov,
        last_clip_status = st.clip_status, last_clip_error = st.clip_err, sync_source = "lua", seq = st.seq,
    }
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
    st.scrub_seq = st.scrub_seq + 1
    st.clip_path = (type(p.clip_path) == "string") and p.clip_path or ""
    M.apply_custom_bones(p, root_off, bones, clamp_fn, r1_fn, r2_fn)
end

function M.make_bookmark(pose, fov_active, fov_deg, roll_deg, dof_ov, dof_en, dof_f, dof_fl, dof_ap, dof_bk)
    return {
        set = true, x = pose.x, y = pose.y, z = pose.z,
        fov = fov_active and fov_deg or (pose.fov > 1 and pose.fov or fov_deg), roll = roll_deg,
        dof_ov = dof_ov, dof_en = dof_en, dof_focus = dof_f, dof_focal = dof_fl, dof_aperture = dof_ap, dof_bokeh = dof_bk,
    }
end

function M.parse_bridge_sync_header(ini, cur)
    local nb = (tonumber(ini.BridgeReady) or 0) ~= 0
    local npa_m = (tonumber(ini.PhotoModeActive) or 0) ~= 0
    local nwsr = (tonumber(ini.WorldSpeedReady) or 0) ~= 0
    local ncr = (tonumber(ini.ClothReady) or 0) ~= 0
    local ncs = ini.LastClipStatus or cur.clip_status
    local nce = ini.LastClipError or ""
    local nt = tonumber(ini.PoseTimeSec) or cur.time_sec
    local nd = tonumber(ini.PoseDurationSec) or cur.dur_sec
    return nb, npa_m, nwsr, ncr, ncs, nce, nt, nd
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
        cats = T.list({ "cat.0", "cat.1", "cat.2", "cat.3", "cat.4", "cat.5", "cat.6", "cat.7", "cat.8", "cat.9", "cat.10" }),
        looks = T.list({ "look.0", "look.1", "look.2", "look.3" }),
        aspects = T.list({ "asp.scope", "asp.uni", "asp.cin", "asp.16_10", "asp.4_3", "asp.cust" }),
        bones = T.list(bks),
        cmodes = T.list({ "cm.0", "cm.1" }),
        axes = T.list({ "ax.0", "ax.1", "ax.2", "ax.3" }),
        slots = T.list({ "slot.1", "slot.2", "slot.3" }),
    }
end

function M.fmt_ram_world(frozen, spd)
    return string.format("%d,%.2f", frozen and 1 or 0, spd)
end

function M.fmt_ram_pose(spd, scrub, paused, expr, look, str, hide_p, yaw, seq)
    return string.format("%.2f,%.4f,%d,%d,%d,%.1f,%d,%.1f,%d",
        spd, scrub, paused and 1 or 0, expr, look, str * 100.0, hide_p and 1 or 0, yaw, seq)
end

function M.fmt_ram_gizmo(vis, anat, sel, b, r)
    return string.format("%d,%d,%d,%.1f,%.1f,%.1f,%.3f,%.3f,%.3f",
        vis and 1 or 0, anat and 1 or 0, sel - 1, b[1], b[2], b[3], r[1], r[2], r[3])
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
        st.scrub_norm = clamp_fn(p_src.scrub_norm, 0, 1); st.scrub_seq = st.scrub_seq + 1; scrubbed = true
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
