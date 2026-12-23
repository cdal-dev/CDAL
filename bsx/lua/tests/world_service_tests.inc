void world_service_test(const fs::path&) {
    // BSX.asi answers the reads (bsx/tests/test_world.cpp). Here they only say so, whatever the settings are.
    {
        ServerCommandsFixture fix;
        Fake fake;
        Host host(fake.api, fs::path(), fix.requirements(), configured_limits(fake.api));
        CHECK(host.start());
        fake.frame(1);
        const auto* ws = host.world_service();
        // Only the first version of the table: nobody may think it has the functions BSX.asi added.
        CHECK(ws && ws->struct_size == offsetof(bsx_world_service_v1, raycast) && ws->api_version == 1);
        CHECK(BSX_WORLD_HAS(ws, queue_teleport) && !BSX_WORLD_HAS(ws, raycast) && !BSX_WORLD_HAS(ws, read_ui_state));

        char err[256]{};
        const auto moved = [&](bsx_result result) {
            return result == BSX_E_UNAVAILABLE && std::string(err).find("same release") != std::string::npos;
        };
        bsx_world_player_state_v1 ps{sizeof(ps)};
        CHECK(moved(ws->snapshot_player_state(ws->context, &ps, err, sizeof(err))));
        size_t count = 7, total = 7;
        CHECK(moved(ws->snapshot_actors(ws->context, nullptr, 0, &count, &total, err, sizeof(err))));
        CHECK(count == 0 && total == 0);
        CHECK(moved(ws->snapshot_weather(ws->context, nullptr, err, sizeof(err))));
        CHECK(moved(ws->read_stat(ws->context, 0, 0, nullptr, err, sizeof(err))));

        CHECK(ws->queue_stat_add(ws->context, 0, 100, err, sizeof(err)) == BSX_E_UNAVAILABLE);
        CHECK(std::string(err).find("ServerCommands=1") != std::string::npos);
    }

    // ServerCommands=1: requires WORLD_READY, game thread, exact build, and valid bounds.
    {
        ServerCommandsFixture state;
        Fake fake;
        fake.settings["ServerCommands"] = 1;
        Host host(fake.api, fs::path(), state.requirements(), configured_limits(fake.api));
        CHECK(host.start());
        fake.frame(1);

        const auto* ws = host.world_service();
        char err[256]{};
        CHECK(ws->queue_teleport(ws->context, 1.0f, 2.0f, 3.0f, 0, 0.0f, err, sizeof(err)) == BSX_E_UNAVAILABLE);
        CHECK(std::string(err) == "world is not ready");

        bsx_world_ready_event ready{sizeof ready, 0};
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        fake.frame(2);

        // Bounds checks return BSX_E_ARGS.
        CHECK(ws->queue_stat_add(ws->context, 0, 0, err, sizeof(err)) == BSX_E_ARGS);
        CHECK(ws->queue_inventory_add(ws->context, 2075, 0, err, sizeof(err)) == BSX_E_ARGS);
        CHECK(ws->queue_set_time(ws->context, 24, 0, 0, 1, err, sizeof(err)) == BSX_E_ARGS);
        CHECK(ws->queue_set_weather(ws->context, -1.0f, 0, 0, 0, 0, 0, 0, err, sizeof(err)) == BSX_E_ARGS);
        CHECK(ws->queue_teleport(ws->context, 1e8f, 0.0f, 0.0f, 0, 0.0f, err, sizeof(err)) == BSX_E_ARGS);

        // Valid queue_* calls succeed and reach server command hooks.
        CHECK(ws->queue_stat_add(ws->context, 0, 500, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_inventory_add(ws->context, 2075, 250, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_inventory_remove(ws->context, 0, 2, 1, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_set_time(ws->context, 14, 30, 0, 1, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_set_weather(ws->context, 0.8f, 0.8f, 0.9f, 90.0f, 5.0f, 0.9f, 0.0f, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_reset_weather(ws->context, err, sizeof(err)) == BSX_OK);
        CHECK(ws->queue_teleport(ws->context, 10.0f, 20.0f, 30.0f, 1, 90.0f, err, sizeof(err)) == BSX_OK);
        CHECK(state.queued.size() == 1 && state.queued[0] == std::make_pair(0u, int64_t(500)));
        CHECK(state.inv_adds.size() == 1 && state.inv_adds[0].row == 2075 && state.inv_adds[0].count == 250);
        CHECK(state.inv_removes.size() == 1 && state.inv_removes[0].slot == 2);
        CHECK(state.times.size() == 1 && state.teleports.size() == 1 && state.reset_weather_calls == 1);

        // Wrong-thread access must refuse safely.
        bsx_result off_thread_result = BSX_OK;
        std::thread off_thread([&] {
            char terr[128]{};
            off_thread_result = ws->queue_reset_weather(ws->context, terr, sizeof(terr));
        });
        off_thread.join();
        CHECK(off_thread_result == BSX_E_UNAVAILABLE);

        // Non-exact build refuses server commands cleanly.
        state.build = 0;
        CHECK(ws->queue_stat_add(ws->context, 0, 100, err, sizeof(err)) == BSX_E_UNAVAILABLE);
        CHECK(std::string(err).find("exact game build") != std::string::npos);
    }
}
