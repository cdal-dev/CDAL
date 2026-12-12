-- Read-only starting points. Use the same scene format and load scopes as
-- saved presets. Light positions travel with the subject, never a save file.
local catalog = require("pose_catalog")

local function lamp(rgb, intensity, x, y, z, width)
  return {
    enabled = true, kind = width and 1 or 0, two_side = true, mood = 1,
    r = rgb[1], g = rgb[2], b = rgb[3], intensity = intensity,
    range = 12, soft_width = width or 0.18, height = width or 0.6,
    rel_kliff = {x, y, z},
  }
end

local function scene(id, opt)
  local p = catalog.poses[opt.clip]
  local joints = {}
  for i = 1, 19 do joints[i] = {0, 0, 0} end
  return {
    id = id, label_key = "scene." .. id,
    scene = {
      schema = "photo_studio_pose_preset", v = 2,
      pose = {
        pack_id = "curated", cat_idx = p.cat_idx, pose_idx = p.pose_idx,
        clip_path = p.male_clip, pose_active = true, pose_paused = true,
        scrub_norm = opt.frame, pose_speed = 1, hide_idle_props = true,
        expr_idx = opt.expression, look_idx = opt.look or 0, look_strength = 0.65,
        yaw_deg = 0, offset_x = 0, offset_z = 0,
      },
      camera = {
        fov_active = true, fov_deg = opt.fov, roll_deg = opt.roll or 0,
        letterbox_enabled = opt.wide == true, letterbox_aspect_idx = 1,
      },
      dof = {override = true, enabled = true, focus = opt.focus, focal = opt.focal,
             aperture = opt.aperture, bokeh = 5},
      env = {applied = true, time_idx = opt.time, weather_idx = opt.weather},
      bones = {anatomical_limits = true, pyr = joints, root_off = {0, 0, 0}, ik_rel = {}},
      cloth = {freeze = false, wind_ov = opt.wind ~= nil, dir = opt.dir or 90,
               speed = opt.wind or 0, lift = opt.lift or 0, world_scale = 1,
               grav_ov = false, grav_scale = 1},
      lights = {active_idx = 1, disable_lantern = true, show_handles = false, lights = opt.lights},
      grid = {enabled = false},
    },
  }
end

return {
  scene("golden", {
    clip = 14, frame = 0.36, expression = 1, look = 3,
    fov = 43, focus = 3.0, focal = 72, aperture = 2.8, time = 3, weather = 2,
    lights = {
      lamp({255, 202, 139}, 19, -1.6, 2.1, -1.8, 1.5),
      lamp({255, 141, 54}, 28, 1.2, 2.4, 1.6),
      lamp({172, 206, 255}, 6, 1.6, 1.2, -1.5),
    },
  }),
  scene("duel", {
    clip = 36, frame = 0.54, expression = 3, wide = true, roll = -4,
    fov = 57, focus = 4.5, focal = 48, aperture = 4, time = 4, weather = 3,
    wind = 12, dir = 245,
    lights = {
      lamp({255, 104, 60}, 22, -2.0, 1.6, 0.4),
      lamp({86, 164, 255}, 23, 1.7, 2.1, 0.8),
      lamp({255, 224, 193}, 12, 0, 2.0, -2.4, 1.1),
    },
  }),
  scene("storm", {
    clip = 43, frame = 0.28, expression = 4, wide = true,
    fov = 62, focus = 5.5, focal = 40, aperture = 5.6, time = 4, weather = 6,
    wind = 21, dir = 225, lift = 1.5,
    lights = {
      lamp({120, 157, 255}, 31, 1.4, 3.3, 1.4),
      lamp({173, 205, 255}, 18, -1.6, 2.5, -2.0, 2),
      lamp({255, 208, 158}, 7, 0.8, 1.9, -1.5),
    },
  }),
  scene("moon", {
    clip = 34, frame = 0.42, expression = 6,
    fov = 48, focus = 3.8, focal = 58, aperture = 3.2, time = 5, weather = 1,
    lights = {
      lamp({134, 184, 255}, 32, -1.4, 3.0, 1.5),
      lamp({116, 135, 205}, 12, 1.8, 1.8, -2.2, 1.8),
      lamp({255, 176, 112}, 5, -0.8, 0.8, -1.4),
    },
  }),
  scene("studio", {
    clip = 15, frame = 0.2, expression = 0, look = 3,
    fov = 36, focus = 2.8, focal = 85, aperture = 2.2, time = 2, weather = 3,
    lights = {
      lamp({255, 232, 210}, 25, -1.4, 2.3, -1.8, 1.6),
      lamp({200, 223, 255}, 11, 1.7, 1.4, -1.6, 1.2),
      lamp({255, 248, 229}, 20, 0.8, 2.2, 1.4),
    },
  }),
  scene("motion", {
    clip = 57, frame = 0.51, expression = 22, wide = true, roll = 8,
    fov = 70, focus = 4, focal = 35, aperture = 5.6, time = 1, weather = 2,
    wind = 15, dir = 105, lift = 4,
    lights = {
      lamp({98, 229, 255}, 26, -1.8, 1.0, 1.5),
      lamp({255, 159, 81}, 21, 2.1, 2.2, -0.9),
      lamp({225, 238, 255}, 15, -0.8, 2.8, -2, 1.3),
    },
  }),
}
