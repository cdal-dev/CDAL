"""Guard the native paths that the API 9 mock host does not execute."""
from pathlib import Path


SOURCE = (Path(__file__).resolve().parents[2] / "bsx/lua/blood_physics_runtime.cpp").read_text(
    encoding="utf-8"
)


def _function(signature: str) -> str:
    start = SOURCE.index(signature)
    return SOURCE[start:SOURCE.index("\n}", start)]


def test_body_decal_minimum_is_explicit_and_filtered_lists_restore_native_caps():
    for setter in ("bool set_max_body_decals(", "bool set_blood_settings("):
        assert "max_body_decals_explicit.store(true" in _function(setter)
    caps = _function("void desired_body_decal_caps(")
    assert "explicit_cap && tuning_active" in caps
    assert "cfg_cap + 1" in caps
    assert "tuning_active && !explicit_cap" in caps
    assert "if (!matches)" in caps and "out_thresh = orig_thresh" in caps
    assert "seh_sync_decal_list_caps(list, true, actor_matches)" in _function(
        "uint8_t __fastcall detour_try_create_decal("
    )
    assert "body_blood_owner(owner_actor) == filter" in _function("void __fastcall detour_update_decal_list(")


def test_owner_filters_cover_gpu_spatter_and_global_wound_count():
    create = _function("uint8_t __fastcall detour_try_create_decal(")
    build = _function("void __fastcall detour_build_skinned_decal_instance(")
    assert "decal_owner_for_uid(desc_uid, true, owner)" in create
    assert build.index("decal_owner_for_uid(uid)") < build.index("seh_tune_body_blood_gpu_instance(")
    assert "npc_only.load" in _function("void drain_player_spatters_on_frame(")
    assert "seh_is_player_spatter_elem694(elem)" in _function("bool seh_expire_player_fading_decals(")
    for setter in ("player_only", "npc_only", "multi_hit_count", "settings"):
        assert "sync_multi_hit_blood_count_locked()" in _function(f"bool set_blood_{setter}(")
    sync = _function("void sync_multi_hit_blood_count_locked(")
    assert sync.index("body_blood_filter()") < sync.index("restore_multi_hit_blood_count_locked()") < sync.index(
        "seh_write_u8("
    )


def test_spawned_blood_handle_and_async_emitter_share_the_slider_lifetime():
    tick = _function("void tick_blood_spawner_on_frame(")
    splatter = tick.split("case BloodVfxKind::WallSplatter:", 1)[1].split("break;\n        }", 1)[0]
    assert "splatter_ttl_ms" in splatter and "pool_ttl_ms" not in splatter
    assert "spawned_blood_lifetime_ms(pool_lf)" in tick
    assert "spawned_blood_lifetime_ms(pool_lf, true)" in tick
    spawn = _function("bool spawn_native_blood_vfx_on_frame(")
    assert spawn.index("tag_in.lifetime_sec") < spawn.index("t_blood_vfx_spawn_tag = tag_in")
    assert "ov.min_pool_life_sec = tag.lifetime_sec" in SOURCE
    assert "tag.kind == 2u ? ov.splat_life" in SOURCE


def test_server_falls_only_run_from_the_server_command_queue():
    # ProcessFall (6211) needs memory that only the game's server threads have (PF-846).
    calls = [line for line in SOURCE.splitlines() if "seh_call_server_fall_for_key(" in line]
    assert len(calls) == 2, calls  # its definition and the call in run_server_fall
    assert "seh_call_server_fall_for_key(" in _function("void run_server_fall(")
    trigger = _function("bool trigger_living_fall(")
    assert "detail::fall_route(" in trigger and "return queue(fall, error);" in trigger
    adapter = (Path(__file__).resolve().parents[2] / "bsx/lua/cdal_adapter.cpp").read_text(encoding="utf-8")
    assert adapter.count("run_server_fall(") == 1
    assert adapter.count("drain_living_fall(cmd)") == 1
    drain = adapter.index("void __cdecl execute_queued_detour(")
    assert drain < adapter.index("drain_living_fall(cmd)") < adapter.index("\n}", drain)
