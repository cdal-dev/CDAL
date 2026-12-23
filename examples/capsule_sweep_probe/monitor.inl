// Only the worker touches key state, files and sounds. Each request is published once.
void monitor(cdal::Feature& feature, bool camera, const std::wstring& base) {
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    const auto ini = base + L".ini";
    unsigned sequence = 0, shown = 0, step = 0;
    bool lastDown = true, lastUp = true, study = false, street = false, cancel = false;
    HMODULE mod = nullptr;
    ULONGLONG sent = 0, deadline = 0, next = 0;
    bool warned = false;
    logLine(
        "Ready. PgDn ground, PgUp forward=%s, Ctrl+PgUp vehicle layers, Ctrl+PgDn study, Shift+PgUp crowd.",
        camera ? "on" : "off");
    for (;;) {
        Sleep(12);
        while (shown < 3 && samples[shown].ready.load(std::memory_order_acquire)) {
            const Sample& s = samples[shown++];
            logLine("NATIVE sample=%u layer=0x%X mode=%u kind=%u flags=%08X options=%u/%u "
                    "A=(%.3f %.3f %.3f) B=(%.3f %.3f %.3f) r=%.3f travel=%.3f",
                    shown, s.layer, s.mode, s.kind, s.filter, s.initial, s.option, s.a.x, s.a.y, s.a.z, s.b.x,
                    s.b.y, s.b.z, s.radius, len(s.end - s.start));
        }
        State state = phase.load(std::memory_order_acquire);
        if (state == State::Done) {
            report(job, freq.QuadPart);
            footprint(job);
            if (mod) {
                FreeLibrary(mod);
                mod = nullptr;
            }
            if (job.stop) {
                if (street) finishCrowd("stopped");
                feature.off(job.error);
                return;
            }
            if (study) {
                if (job.error[0]) {
                    logLine("STUDY ABORT step=%u", step);
                    sound(false, true);
                    study = false;
                } else if (++step >= stageCount) {
                    logLine("STUDY END steps=%u", step);
                    sound(true, false);
                    study = false;
                } else
                    next = GetTickCount64() + 60;
            }
            if (street) next = GetTickCount64() + crowdPause;
            phase.store(State::Idle, std::memory_order_release);
        } else if (state == State::Pending && GetTickCount64() - sent > maxAge) {
            if (phase.compare_exchange_strong(state, State::Idle, std::memory_order_acq_rel)) {
                logLine("#%u SKIP no game frame within %llu ms", sequence, maxAge);
                if (mod) {
                    FreeLibrary(mod);
                    mod = nullptr;
                }
                job.service = nullptr;
                sound(false, true);
                study = false;
                if (street) finishCrowd("because no frame came");
                street = false;
            }
        } else if (state == State::Running && !warned && GetTickCount64() - sent > 1500) {
            warned = true;
            logLine("#%u still on frame, waiting before allowing another test", sequence);
        }
        const bool down = (GetAsyncKeyState(VK_NEXT) & 0x8000) != 0;
        const bool upKey = (GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0;
        const bool pressDown = down && !lastDown && !upKey;
        const bool pressUp = upKey && !lastUp && !down;
        lastDown = down;
        lastUp = upKey;
        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        // Remember cancellation even if a frame owns the current request.
        // Leave that request and its service reference alone until it finishes.
        const auto now = GetTickCount64();
        if (study && (now > deadline || !foreground() || (pressDown && ctrl))) cancel = true;
        if (street && (now > deadline || !foreground() || (pressUp && shift))) cancel = true;
        if (phase.load() != State::Idle) continue;
        if (study) {
            if (cancel) {
                logLine("STUDY CANCEL step=%u", step);
                study = false;
                continue;
            }
            if (now < next) continue;
        } else if (street) {
            if (cancel) {
                finishCrowd(now > deadline ? "after its two minutes" : "on request");
                sound(true, false);
                street = false;
                continue;
            }
            if (now < next) continue;
        } else {
            if ((!pressDown && !pressUp) || !foreground()) continue;
            if (pressUp && !camera) {
                logLine("PgUp camera feature off");
                sound(false, true);
                continue;
            }
            if (pressDown && ctrl) {
                study = true;
                cancel = false;
                step = 0;
                deadline = now + 30000;
            } else if (pressUp && shift) {
                street = true;
                cancel = false;
                totals = {};
                deadline = now + crowdLimit;
                sound(true, false);
            }
        }
        job = Request{};
        job.kind = study       ? Kind::Study
                   : street    ? Kind::Crowd
                   : pressDown ? Kind::Down
                   : ctrl      ? Kind::Vehicle
                               : Kind::Forward;
        job.sequence = ++sequence;
        job.stage = study ? step : 0;
        if ((street || (!study && pressUp)) && !config(ini.c_str(), job.cfg)) {
            logLine("#%u SKIP invalid [Forward] settings", sequence);
            sound(false, true);
            street = false;
            continue;
        }
        if (GetModuleHandleExW(0, L"BSX.asi", &mod)) job.service = getWorld(mod);
        if (!job.service) {
            if (mod) {
                FreeLibrary(mod);
                mod = nullptr;
            }
            logLine("#%u SKIP BSX.World/1 not available, update BSX", sequence);
            sound(false, true);
            study = street = false;
            continue;
        }
        const auto& c = job.cfg;
        if (study)
            logLine("#%u BEGIN Study step=%u", sequence, step);
        else
            logLine("#%u BEGIN %s radius=%.3f totalHeight=%.3f tilt=%.2f reach=%.2f lead=%.2f lift=%.2f",
                    sequence, keyName(job.kind), c.radius, c.height, c.tilt, c.reach,
                    job.kind == Kind::Down || street ? 0.f : c.lead, job.kind == Kind::Down ? 2.f : c.lift);
        warned = false;
        sent = job.time = GetTickCount64();
        phase.store(State::Pending, std::memory_order_release);
    }
}
