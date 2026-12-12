-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Appended to the test copy of main.lua by photo_studio_session.cmake.
local step, scenes = 0, require("studio_scenes")
bsx.on("frame", function()
  if not world_ready then return end
  step = step + 1
  if step == 1 then
    assert(server_enabled() == server and (W.freecam_cb ~= nil) == server)
    assert(server_setting({}) == server, "legacy API 9 capability check")
    assert(game.photo.status().world_speed == 1 and not game.photo.status().world_frozen)
    assert(acquire_capture() == server)
    release_capture()
    local bad_clip = { pose = { pose_active = true, clip_path = string.rep("x", 240) } }
    assert(not presets.apply_scene(bad_clip), "invalid pose must fail the scene")
    local original_play = push_pose_play
    push_pose_play = function() return false, "pose rejected" end
    local ok, why = presets.apply_scene(scenes[1].scene)
    push_pose_play = original_play
    assert(not ok and why == "pose rejected", "scene lost the pose error")
    local old = presets.capture_scene("Before")
    old.pose.offset_x, old.pose.expr_idx, old.pose.yaw_deg = 0.25, 3, 55
    old.bones.root_off[1], old.bones.pyr[1][1] = 0.3, 11
    old.cloth.world_scale = 0
    old.camera.fov_active, old.camera.fov_deg = true, 48
    assert(presets.apply_scene(old))
    assert(game.photo.status().offset_x == 0.25)
    if server then
      assert(game.world.wind_scale() == 0 and game.camera.fov() == 48)
      world_speed_ready = false
      apply_world_speed_state(0, true, true)
      assert(game.world.game_speed() < 0.1)
    else
      local ready = world_speed_ready
      world_speed_ready = false
      assert(not presets.apply_scene({camera = {world_frozen = true}}, {cam_dof = true}))
      world_speed_ready = ready
      assert(not presets.capture_scene("Rejected").camera.world_frozen)
    end
    reset_state()
    on_world_entered()
    local saved = presets.capture_scene("After")
    assert(saved.pose.offset_x == 0 and saved.pose.expr_idx == 0 and saved.pose.yaw_deg == 0)
    assert(saved.bones.root_off[1] == 0 and saved.bones.pyr[1][1] == 0)
    assert(game.world.wind_scale() == 1)
    if server then
      assert(game.camera.fov() == nil and game.world.game_speed() == nil)
      local camera = {freecam_active = true, cam_pos = {x = 21, y = 12, z = 45,
        forward = {x = 1, y = 0, z = 0}}}
      assert(presets.apply_scene({camera = camera}, {cam_pos_env = true}))
      local restored = game.camera.pose()
      assert(restored.x == 21 and restored.fwd_x > 0.99)
    end
    nudge_player_transform(0.25, 0)
    assert(game.photo.status().offset_x == 0.25)
    assert(#scenes == 6 and #pack_list == 15)
  elseif step <= 1 + #scenes then
    local scene = scenes[step - 1].scene
    gizmo.bones[1][1] = 12
    assert(presets.apply_scene(scene))
    local st = game.photo.status()
    assert(st.pose_active and st.clip_path == scene.pose.clip_path and st.pose_paused)
    assert(math.abs(st.scrub_norm - scene.pose.scrub_norm) < 0.001)
    assert(gizmo.bones[1][1] == 0 and lights.export_state().lights[1].enabled)
  elseif step == 2 + #scenes then
    apply_world_speed_state(0, true, true)
    assert(game.photo.status().world_frozen)
    reset_studio()
    local clean = presets.capture_scene("Clean")
    assert(not clean.pose.pose_active and not clean.camera.freecam_active)
    assert(not game.photo.status().world_frozen and not clean.lights.lights[1].enabled)
    assert(not clean.grid.enabled)
  else
    local index = step - 2 - #scenes
    local pack = pack_list[index]
    if not pack then return end
    local entries = catalog.load_pack_entries(bsx.fs, pack.id)
    assert(#entries == pack.count and #entries > 0, pack.id)
    pose_panel:set_items(W.pose_lb, catalog.build_listbox_items(entries).items, 0)
    if index == #pack_list then bsx.log("PHOTO_SESSION_OK") end
  end
end)
