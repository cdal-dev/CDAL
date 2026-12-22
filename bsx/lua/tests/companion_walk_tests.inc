// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void support_walk_tests() {
    using namespace companions;
    namespace w = companions::walk;
    const uint64_t hire = UINT64_C(0x100000302);
    constexpr uint32_t owner = 101, recruit = 202;
    constexpr uint64_t world = 8, serial = 15, stamp = 25000;
    {
        using P = w::Selection;
        P p{};
        CHECK(p.actor==UINT32_MAX && p.result==UINT32_MAX && p.same_lock==-1);
        CHECK(p.mark(P::OwnerLock,201,55,stamp));
        CHECK(!p.mark(P::OwnerHeld,202,55,stamp+1));
        CHECK(!p.mark(P::OwnerHeld,201,56,stamp+1));
        CHECK(p.mark(P::OwnerHeld,201,55,stamp+2));
        CHECK(p.mark(P::Limit,201,55,stamp+3));
        CHECK(p.mark(P::Record,201,55,stamp+3));
        CHECK(p.mark(P::ActorLock,201,55,stamp+3));
        CHECK(!p.mark(P::OwnerLock,201,55,stamp+4));
        CHECK(std::string_view(p.label())=="actor-lock" && p.rejected==3 && p.since==stamp+3);
        CHECK(!p.followup(6000,false));
        p.next = 6000;
        CHECK(!p.followup(5999,false) && p.followup(6000,false));
        CHECK(!p.followup(6001,false) && !p.followup(15000,true));
        CHECK(p.followup(15000,false) && p.followup(30000,false) && p.followup(60000,false));
        CHECK(!p.followup(70000,false));
        CHECK(p.mark(P::ActorHeld,201,55,stamp+70001));
        CHECK(p.mark(P::ActorUnlock,201,55,stamp+70001));
        CHECK(p.mark(P::ActorFree,201,55,stamp+70001));
        CHECK(p.mark(P::OwnerUnlock,201,55,stamp+70001));
        CHECK(p.mark(P::Count,201,55,stamp+70001));
        CHECK(p.mark(P::Spawn,201,55,stamp+70001));
        CHECK(p.mark(P::Returned,201,55,stamp+70001));
        CHECK(p.seen==((1u<<(P::Returned+1))-2) && std::string_view(p.label())=="returned");
        P sparse{};
        CHECK(sparse.mark(P::OwnerHeld,300,0,stamp));
        CHECK(sparse.mark(P::Returned,300,0,stamp+1));
        CHECK(!(sparse.seen & (1u<<P::Count)) && !sparse.verified);
        sparse.next = 6000;
        CHECK(!sparse.followup(90001,false));
    }
    Capture c{};
    c.log_until = c.roster_until = stamp + 2000;
    c.watch_owner = owner;
    c.watch_count = 1;
    c.watched[0] = {hire, c.roster_until, recruit};
    auto& t = c.trial;
    t.hire = hire;
    t.tick = stamp - 7000;
    t.owner = owner;
    t.actor = recruit;
    t.row = 6900;
    t.timer_seen = true;
    auto& window = t.window;
    TimerSample sample{295285, 415285, 987, 0, 1, recruit, recruit, 358};
    window.note(CaptureKind::TimerRequest, sample, recruit, 3500, stamp - 3500);
    window.started_game = window.last_game = sample.start;
    window.actor_type = DistanceActor::ChildOnly;
    CHECK(!w::current(c, world, stamp));
    sample.row = UINT16_MAX;
    window.note(CaptureKind::TimerApply, sample, recruit, 3516, stamp - 3484);
    auto signal_for = [&](const AiAction& action, uint64_t game) {
        return w::Signal::from(c, world, stamp, game, serial, recruit, action);
    };
    const auto signal = signal_for(w::idle, sample.start + 4516);
    CHECK(signal.id && signal.id.hire == hire);
    CHECK(signal.valid(c, world, stamp + 30, serial));
    {
        using S = w::Submit;
        QuickSlot slot{};
        slot.support = slot.cached_open = slot.visible = slot.select_enabled = 1;
        slot.group = 0;
        slot.input = 3;
        CHECK(w::confirm(slot));
        auto other = slot;
        other.input = 4; CHECK(!w::confirm(other));
        other = slot; other.self = 1; CHECK(!w::confirm(other));
        other = slot; other.group = 7; CHECK(!w::confirm(other));
        other = slot; other.support = 0; CHECK(!w::confirm(other));
        other = slot; other.row = 25; CHECK(!w::confirm(other));
        auto state = c;
        w::Wheel wheel{};
        auto start = [&](bool press, uint64_t dt, uint32_t ended=0) {
            return wheel.begin(slot,state,true,press,world,stamp+dt,222,ended);
        };
        CHECK(state.quick_slot(CaptureKind::SlotInput,slot,stamp,true));
        CHECK(state.trial.actor == recruit && state.trial.window.paired(stamp));
        CHECK(start(true,0) == S::Present);
        CHECK(start(false,30) == S::Close);
        CHECK(start(false,50,recruit) == S::Leaving);
        state.trial = {hire,0,owner,0,t.row};
        state.watch_count = 0; // the array still contains the previous actor
        CHECK(start(true,100) == S::Send && wheel.from_input);
        CHECK(start(true,155) == S::Busy);
        CHECK(start(false,480) == S::Close);
        CHECK(wheel.tick == stamp+100 && wheel.hire == hire);
        wheel.dispatch = true;
        CHECK(start(false,950) == S::Busy);
        wheel.reported = true;
        wheel.path.mark(w::Selection::ActorLock,201,77,stamp+1800);
        CHECK(start(false,1950) == S::Send && !wheel.from_input);
        CHECK(!wheel.path.seen && !wheel.path.tid && wheel.path.actor==UINT32_MAX);
        CHECK(start(true,2000) == S::Unavailable);
        CHECK(!wheel.fresh(world+1,stamp+2000));
        CHECK(!wheel.fresh(world,stamp+6950));
        state.loading = true;
        CHECK(start(true,0) == S::Unavailable);
        state.loading = false;
        CHECK(wheel.begin(slot,state,false,true,world,stamp,222,0) == S::Unavailable);
        w::DeadlineReport expiry{stamp,hire,428653,298653,owner,0,"selected",false};
        CHECK(expiry.quiet(stamp+17,owner,hire,298653));
        CHECK(!expiry.quiet(stamp+17,owner,hire,298654));
        CHECK(!expiry.quiet(stamp+17,owner+1,hire,298653));
        CHECK(!expiry.quiet(stamp+17,owner,uint32_t(hire),298653));
        CHECK(!expiry.quiet(stamp+8000,owner,hire,298653));
        expiry.seconds=10; CHECK(!expiry.quiet(stamp+17,owner,hire,298653));
        expiry.seconds=0; expiry.silent=true;
        CHECK(!expiry.quiet(stamp+17,owner,hire,298653));
    }
    {
        w::Request recall{signal.id,w::Order::Recall,stamp,signal,{5,2,6}};
        CHECK(recall.valid(c,world,stamp+100,serial));
        CHECK(!recall.valid(c,world,stamp+251,serial));
        CHECK(!recall.valid(c,world,stamp,serial+1));
        recall.kind = w::Order::Dismiss;
        CHECK(recall.valid(c,world,stamp,serial+1));
        CHECK(recall.valid(c,world,stamp+264,serial+1)); // first live dismissal missed the old 250 ms budget
        CHECK(!recall.valid(c,world,stamp+2001,serial+1));
        CHECK(!recall.valid(c,world+1,stamp,serial));
        ++recall.id.uid;
        CHECK(!recall.valid(c,world,stamp,serial));
        auto pre = c;
        pre.trial.window = {};
        pre.trial.timer_seen = false;
        auto effect = window.request;
        w::ManualArm arm{world,hire,t.tick,owner,t.tick,stamp-5,serial,recruit,222};
        w::Timing options{};
        CHECK(options.wait == 0 && options.stay == SupportWindow::manual_ms);
        for (auto wait : {10u,30u,60u,w::Timing::native,0u}) {
            options.cycle_wait();
            CHECK(options.wait == wait && options.override_wait() == (wait != w::Timing::native));
            CHECK(options.stay == SupportWindow::manual_ms);
        }
        options.cycle_stay();
        CHECK(!options.override_stay() && options.stay == 120000 && !options.wait);
        options.cycle_stay();
        CHECK(options.override_stay() && options.stay == 300000 && !options.wait);
        options.cycle_stay();
        CHECK(options.stay == SupportWindow::manual_ms);
        CHECK(arm.wheel_match(pre,world,stamp));
        CHECK(!arm.wheel_match(pre,world+1,stamp));
        ++pre.trial.tick;
        CHECK(!arm.wheel_match(pre,world,stamp));
        --pre.trial.tick;
        for (bool second : {false,true}) {
            // Actual first test deadline. The server sampled its clock
            // 3,257 ms before the timer applied. Both paths use one local.
            constexpr uintptr_t sp=0x200, clan=0x600, player=0x800, parts=0xa00, list=0xc00, lock=0xd00;
            constexpr uint64_t start=618588;
            w::DeadlineFrame frame{second,0x100,0x500,sp,sp+0x100,clan,second?start:120000};
            std::array<unsigned char,4096> mem{};
            const auto put = [&](uintptr_t p,auto value) { std::memcpy(mem.data()+p,&value,sizeof value); };
            const auto read = [&](uintptr_t p,auto& out) {
                if (p>mem.size()-sizeof out) return false;
                std::memcpy(&out,mem.data()+p,sizeof out);
                return true;
            };
            const auto scope = sp+(second?0xa0:0x60);
            constexpr uintptr_t character_table=123, user_table=789;
            put(scope,lock); put(player+8,lock); put(player,character_table);
            put(clan,uintptr_t{456}); put(clan+8,player); put(player+0x60,owner);
            put(player+0x68,parts); put(parts+0x110,clan);
            put(clan+layout::support,Span{list,1,4}); put(list,hire);
            CHECK(frame.slot() == sp+(second?0x120:0x78));
            put(frame.slot(),uint64_t{748588});
            uint64_t before=0,after=0;
            auto check = [&]() {return frame.check(arm,456,character_table,user_table,start+1,before,after,read);};
            CHECK(!check() && before==748588 && after==start);
            arm.timing.wait=30;
            CHECK(!check() && after==start+30000);
            arm.timing.wait=w::Timing::native;
            CHECK(check());
            arm.timing.wait=0;
            const auto valid=mem;
            // The wheel owner is the controlled character. The session user
            // may have the same supplied key in a stale or misread sample.
            const auto rejects = [&](std::string_view reason) {
                after = 0;
                const auto* error = check();
                CHECK(error && reason == error && !after);
                mem = valid;
            };
            put(player,user_table); rejects("session-user");
            put(player,uintptr_t{987}); rejects("character-type");
            put(clan,uintptr_t{}); rejects("clan-type");
            put(clan+8,uintptr_t{}); rejects("owner-read");
            put(parts+0x110,uintptr_t{}); rejects("clan-link");
            put(player+0x60,owner+1); rejects("owner-key");
            put(scope,uintptr_t{1}); rejects("scope");
            put(clan+0xd8,start+9000); rejects("prior-deadline");
            put(clan+layout::called_count,1u); rejects("called-party");
            put(clan+layout::active+8,1u); rejects("active-party");
            // Replay Luke's manual summon with the actual wheel deadline.
            auto live = arm;
            live.owner = 2685403137u;
            live.hire = 770;
            put(player+0x60,live.owner); put(list,live.hire);
            auto latest = frame;
            // Repeat on both back-to-back summons and the failed retry run.
            for (uint64_t original : {381806u,428653u,445074u,256815u}) {
                const uint64_t sent = original - 130000;
                put(frame.slot(),original);
                latest.saved = second ? sent : 120000;
                for (auto wait : {0u,10u,30u,60u,0u}) {
                    live.timing.wait = wait;
                    after = UINT64_MAX;
                    CHECK(!latest.check(live,456,character_table,user_table,sent+1,before,after,read));
                    CHECK(before == original && after == sent + wait * 1000);
                    CHECK(wait ? after > sent+1 : after == sent);
                }
            }
            mem=valid;
            put(list,uint64_t{uint32_t(hire)}); CHECK(check()); mem=valid;
            put(clan+layout::support,Span{list,2,4}); CHECK(check()); mem=valid;
            put(frame.slot(),uint64_t{778588}); CHECK(check()); mem=valid;
            ++frame.saved; CHECK(check()); --frame.saved;
            ++frame.bp; CHECK(check()); --frame.bp;
            CHECK(!check() && mem==valid);
        }
        CHECK(arm.accepts(pre,world,stamp,serial,222,effect,effect.start));
        CHECK(!arm.accepts(pre,world,stamp,serial,223,effect,effect.start));
        CHECK(!arm.accepts(pre,world,stamp,serial+1,222,effect,effect.start));
        CHECK(!arm.accepts(pre,world,stamp+101,serial,222,effect,effect.start));
        CHECK(!arm.accepts(c,world,stamp,serial,222,effect,effect.start));
        pre.trial.hire = uint32_t(hire);
        CHECK(!arm.accepts(pre,world,stamp,serial,222,effect,effect.start));
        pre.trial.hire = hire;
        effect.end = effect.start+SupportWindow::manual_ms;
        CHECK(!arm.accepts(pre,world,stamp,serial,222,effect,effect.start));
        auto& extended = pre.trial.window;
        extended.note(CaptureKind::TimerRequest,effect,recruit,3500,stamp-3500);
        CHECK(extended.closed);
        extended = {};
        extended.manual = true;
        extended.note(CaptureKind::TimerRequest,effect,recruit,3500,stamp-3500);
        effect.row = UINT16_MAX;
        extended.note(CaptureKind::TimerApply,effect,recruit,3516,stamp-3484);
        extended.started_game = extended.last_game = effect.start;
        CHECK(extended.active(stamp,effect.start+180000));
        CHECK(!extended.active(stamp,effect.end));
        extended.note(CaptureKind::TimerRemove,effect,recruit,180000,stamp);
        CHECK(!extended.active(stamp,effect.start+180000));
        constexpr uintptr_t sp = 0x1008;
        w::Incoming incoming{0x1000,sp+0x200,sp,sp+0x108,sp+0x64,sp+0x68,10,10};
        auto read = [](uintptr_t p,uintptr_t& v) {
            v = p == sp+0x68 ? sp+0x88 : 123;
            return p == sp+0x68 || p == sp+0x78;
        };
        CHECK(incoming.local(123,read) && incoming.deadline() == sp+0x1a8);
        CHECK(!incoming.local(124,read));
        ++incoming.bp;
        CHECK(!incoming.local(123,read));
        --incoming.bp;
        incoming.top = sp+0x1d7;
        CHECK(!incoming.local(123,read));
    }
    CHECK(!signal.valid(c, world, stamp - 1, serial));
    CHECK(!signal.valid(c, world, stamp + w::Signal::freshness + 1, serial));
    CHECK(!signal.valid(c, world, stamp, serial + 1)); // newer action, even on capture contention
    CHECK(!signal.valid(c, world + 1, stamp, serial));
    CHECK(!signal_for(w::idle, sample.start - 1).id);
    CHECK(!signal_for(w::idle, sample.end - w::Signal::quiet_end).id);
    CHECK(!signal_for(w::idle, sample.end).id);
    CHECK(!w::Signal::from(c, world, stamp, sample.start, serial, owner, w::idle).id);
    for (auto& action_word : w::idle.words) {
        auto wrong = w::idle;
        ++wrong.words[&action_word - w::idle.words];
        CHECK(!signal_for(wrong, sample.start + 4516).id);
    }
    const AiAction battle{{0xa17a8f3e, 0, 0, 975882319, 5}};
    CHECK(!signal_for(battle, sample.start + 110000).id);
    {
        const auto path = signal_for(w::check_path, sample.start + 4516);
        CHECK(path.moving && path.valid(c, world, stamp + 1000, serial));
        CHECK(!path.valid(c, world, stamp + 1000, serial + 1));
        CHECK(!signal_for(w::check_path, sample.end - w::Signal::quiet_end - w::Signal::reserve).id);
        auto extended = c;
        extended.log_until = extended.roster_until = extended.watched[0].verified_until = stamp + 12000;
        CHECK(!path.valid(extended, world, stamp + w::Signal::max_stride + 1, serial));
        using P = w::Pace;
        using R = w::Route;
        CHECK(w::pace_for(4, 6, R::Normal, P::Walk) == P::Walk);
        CHECK(w::pace_for(5, 5, R::Normal, P::Walk) == P::Run);
        CHECK(w::pace_for(4.5f, 3, R::Normal, P::Walk) == P::Jog);
        CHECK(w::pace_for(4.99f, 5, R::Normal, P::Jog) == P::Jog);
        CHECK(w::pace_for(5.f, 5, R::Normal, P::Jog) == P::Run);
        CHECK(w::pace_for(3, 5, R::Normal, P::Jog) == P::Walk);
        CHECK(w::pace_for(7.49f, 9, R::Straight, P::Jog) == P::Run);
        CHECK(w::pace_for(7.5f, 9, R::Straight, P::Jog) == P::Sprint);
        CHECK(w::pace_for(7, 9, R::Straight, P::Run) == P::Run);
        CHECK(w::pace_for(6, 9, R::Straight, P::Run) == P::Run);
        CHECK(w::pace_for(4.49f, 9, R::Straight, P::Run) == P::Jog);
        CHECK(w::pace_for(32.914436f, 6.133895f, R::Normal, P::Jog) == P::Sprint);
        CHECK(w::pace_for(29, 2.8f, R::Normal, P::Run) == P::Walk);
        CHECK(w::pace_for(29, 8, R::Detour, P::Run) == P::Walk);
        CHECK(w::pace_for(29, 12, R::Corner, P::Run) == P::Walk);
        CHECK(w::pace_for(9, 6, R::Normal, P::Walk) == P::Sprint);
        CHECK(w::pace_for(22, 7, R::Normal, P::Run) == P::Sprint);
        CHECK(w::pace_for(17, 7, R::Normal, P::Sprint) == P::Sprint);
        CHECK(w::pace_for(14, 8, R::Normal, P::Sprint) == P::Sprint);
        CHECK(w::pace_for(6.49f, 8, R::Normal, P::Sprint) == P::Run);
        CHECK(w::movement_key(P::Sprint) == 0xd9be2b53);
        w::Trail track;
        for (int i=0; i<=24; ++i) CHECK(track.sample(100+150*i, {float(i),0,0}));
        track.sent(10000, {}, {12,0,0});
        CHECK(track.extend(10010, {24,0,0}, {9,0,0}, P::Jog));
        CHECK(track.extend(10010, {24,0,0}, {4,0,0}, P::Run));
        CHECK(!track.extend(10010, {24,0,0}, {2,0,0}, P::Run));
        CHECK(track.extend(10010, {24,0,0}, {2,0,0}, P::Sprint));
        CHECK(!track.extend(10010, {24,0,0}, {1,0,0}, P::Sprint));
        CHECK(!track.extend(10010, {24,0,0}, {12,0,0}, P::Run));
        CHECK(!track.extend(10010, {0,0,0}, {9,0,0}, P::Run));
        track.sent(11000, {}, {2,0,0});
        CHECK(!track.extend(11010, {24,0,0}, {0.95f,0,0}, P::Walk));
        CHECK(track.extend(11010, {24,0,0}, {1.4f,0,0}, P::Walk));
        CHECK(!track.extend(11010, {24,0,0}, {1.6f,0,0}, P::Walk));
        track.break_path();
        CHECK(!track.extend(10010, {24,0,0}, {9,0,0}, P::Run));
    }

    // The longer gap uses a shorter settle, never an unobserved landing.
    for (float gap : {13.99f,14.f,29.9f,30.f,107.f,180.f,180.1f}) {
        w::Trail path;
        w::Point goal{}, player{gap,0,0};
        for (int i=0;i<5;++i) CHECK(path.sample(100+100*i,{gap-4+i,0,0}));
        w::Recall recovery{};
        const auto delay = gap>=30 ? 16u : 30u;
        auto stable = [&](uint64_t time) {
            recovery.sample(time,player,{});
            return recovery.eligible(time,w::Outcome::Disconnected,path,player,{},goal);
        };
        for (unsigned ms=0;ms<delay;ms+=50) CHECK(!stable(stamp+ms));
        CHECK(!stable(stamp+delay-1));
        CHECK(stable(stamp+delay)==(gap>=14.f && gap<=180.f));
        CHECK(!recovery.eligible(stamp+delay,w::Outcome::Goal,path,player,{},goal));
        if (gap<14.f || gap>180.f) continue;
        CHECK(w::distance(player,goal)>=2.2f && w::distance(player,goal)<=5.f);
        recovery.sent = stamp+delay;
        recovery.interrupt();
        CHECK(recovery.sent==stamp+delay && !stable(stamp+delay+50));
        for (unsigned ms=100;ms<3000;ms+=50) CHECK(!stable(stamp+delay+ms));
        CHECK(stable(stamp+delay+3000));
        recovery.sample(stamp+delay+3050,player,{0.4f,0,0});
        CHECK(!stable(stamp+delay+3100));
        CHECK(!stable(stamp+delay+3500)); // gap in observations
        path.break_path();
        for (unsigned ms=3550;ms<=4400;ms+=50) CHECK(!stable(stamp+delay+ms));
    }

    // Only the adjacent, exact failure of our own completed transition
    // can open a recall. It never grants a second destination.
    {
        auto extended = c;
        extended.log_until = extended.roster_until = extended.watched[0].verified_until = stamp+20000;
        const auto failure = [&](const w::Signal& prior,uint64_t delta, uint64_t next, AiAction action) {
            return w::Signal::from(extended,world,stamp+delta,sample.start+4516+delta,next,
                                   recruit,action,nullptr,&prior);
        };
        auto transition = signal;
        transition.moving = transition.transition = true;
        const auto failed = failure(transition,28,serial+1,w::failed_path);
        CHECK(failed.failed_start==stamp && !failed.moving);
        CHECK(failed.valid(extended,world,stamp+6000,serial+1));
        CHECK(!failed.valid(extended,world,stamp+6001,serial+1));
        CHECK(!failed.valid(extended,world,stamp+30,serial+2));
        CHECK(!failure(signal,28,serial+1,w::failed_path).id);
        CHECK(!failure(transition,28,serial+2,w::failed_path).id);
        CHECK(!failure(transition,351,serial+1,w::failed_path).id);
        CHECK(!failure(transition,28,serial+1,w::wait_exit).id);
        const auto again = failure(failed,1345,serial+2,w::failed_path);
        CHECK(again.failed_start==stamp && !again.valid(extended,world,stamp+6001,serial+2));
        CHECK(!failure(failed,6001,serial+2,w::failed_path).id);
        auto standing = signal;
        standing.standing = true;
        CHECK(standing.valid(extended,world,stamp+2150,serial));
        CHECK(!standing.valid(extended,world,stamp+2151,serial));
        CHECK(!standing.valid(extended,world,stamp+500,serial+1));
        standing.landing = true;
        CHECK(standing.valid(extended,world,stamp+6000,serial));
        CHECK(!standing.valid(extended,world,stamp+6001,serial));
        CHECK(!standing.valid(extended,world,stamp+4100,serial+1));
        standing.standing = false;
        CHECK(!standing.valid(extended,world,stamp+10,serial));
    }

    const auto reject = [&](auto change) {
        Capture altered = c;
        change(altered);
        CHECK(!signal.valid(altered, world, stamp, serial));
    };
    reject([](auto& copy) { copy.loading = true; });
    reject([](auto& copy) { copy.trial.window.closed = true; });
    reject([](auto& copy) { copy.trial.window.actor_type = DistanceActor::Normal; });
    reject([](auto& copy) { ++copy.trial.window.request.uid; });
    reject([](auto& copy) { ++copy.trial.row; });
    reject([](auto& copy) { ++copy.trial.tick; });
    reject([](auto& copy) { ++copy.watch_count; });
    reject([](auto& copy) { copy.watched[0].number &= UINT32_MAX; });
    reject([](auto& copy) { ++copy.watched[0].actor; });
    reject([](auto& copy) { ++copy.watch_owner; });
    reject([&](auto& copy) { copy.watched[0].verified_until = stamp; });
    reject([&](auto& copy) { copy.trial.window.last_game = sample.end - 500; });

    Snapshot s{};
    s.owner_key = owner;
    s.count = 1;
    auto& e = s.entries[0];
    e.mercenary_no = hire;
    e.actor_key = recruit;
    e.character_key = 661;
    e.character_row = t.row;
    e.membership_known = e.actor_verified = 1;
    e.summon_tag = UINT16_MAX;
    e.occupation_mask = 0x22;
    RosterDetails details{};
    details.called.known = true;
    details.support.numbers[0] = hire;
    details.support.count = 1;
    details.support.known = true;
    details.operations.count = 1;
    details.operations.rows[0] = {UINT16_MAX, true};
    CHECK(w::roster(signal.id, s, details));
    const auto reject_roster = [&](auto change) {
        auto other = s;
        auto extras = details;
        change(other, extras);
        CHECK(!w::roster(signal.id, other, extras));
    };
    reject_roster([](auto& snap, auto&) { ++snap.active_count; });
    reject_roster([](auto& snap, auto&) { ++snap.called_count; });
    reject_roster([](auto&, auto& d) { d.called.known = false; });
    reject_roster([](auto& snap, auto&) { snap.count = BSX_COMPANIONS_MAX + 1; });
    reject_roster([](auto& snap, auto&) { ++snap.entries[0].character_key; });
    reject_roster([](auto& snap, auto&) { snap.entries[0].occupation_mask |= 4; });
    reject_roster([](auto& snap, auto&) { snap.entries[0].actor_verified = 0; });
    reject_roster([](auto& snap, auto&) { snap.entries[0].membership_known = 0; });
    reject_roster([](auto& snap, auto&) { snap.entries[0].accompanying = 1; });
    reject_roster([](auto& snap, auto& d) {
        ++snap.count;
        ++d.operations.count;
        snap.entries[1] = snap.entries[0];
        ++snap.entries[1].mercenary_no;
    });
    reject_roster([](auto&, auto& d) { d.operations.rows[0].known = false; });
    reject_roster([](auto&, auto& d) { d.operations.rows[0].node = 0; });
    reject_roster([](auto&, auto& d) { d.support.count = 2; });
    reject_roster([](auto&, auto& d) { d.support.known = false; });
    reject_roster([](auto&, auto& d) { d.support.numbers[0] &= UINT32_MAX; });

    w::EventKey key{};
    key.tail = 505;
    w::Event initial{};
    initial.key = key;
    initial.resolved = 232;
    initial.count = 1;
    initial.rotation[3] = 1;
    for (float& v : initial.scale) v = 1;
    w::Point goal{143.f, 98.f, -208.f};
    auto ev = initial;
    CHECK(ev.prepare(key, owner, goal));
    CHECK(ev.source == owner && ev.has_point == 1 && w::distance(goal, ev.point) == 0);
    CHECK(!ev.prepare(key, owner, goal));
    ev.source = 0;
    ev.has_point = 0;
    ev.point = {};
    CHECK(std::memcmp(&ev, &initial, sizeof ev) == 0);
    ev.key.hash ^= 1;
    CHECK(!ev.prepare(key, owner, goal));
    ev = initial;
    ev.resolved = UINT16_MAX;
    CHECK(!ev.prepare(key, owner, goal));
    ev.resolved = 233;
    CHECK(!ev.prepare(key, owner, goal));
    ev = initial;
    ev.parent = 9;
    CHECK(!ev.prepare(key, owner, goal));
    ev = initial;
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!ev.prepare(key, owner, {nan, 0, 0}));

    w::Trail trail{};
    w::Point player{}, actor{-3, 0, 0};
    uint64_t pc = 100;
    const auto walk_line = [&](int n, float dx, float dz, float dy = 0.f) {
        while (n-- > 0) {
            player.x += dx;
            player.z += dz;
            player.y += dy;
            pc += 50;
            CHECK(trail.sample(pc, player));
        }
    };
    CHECK(trail.sample(pc, player));
    CHECK(!trail.plan(100, player, actor));
    walk_line(40, .25f, 0);
    walk_line(40, 0, .25f);
    const auto first = trail.plan(5000, player, actor);
    CHECK(first && first->x == 9 && first->z == 0 && w::distance(actor, *first) <= w::Trail::max_leg);
    CHECK(trail.plan(5000, player, actor)); // local refusal has not consumed a retry
    if (first) trail.sent(5000, actor, *first);
    CHECK(!trail.plan(5000, player, actor));
    CHECK(!trail.plan(7000, player, actor));
    CHECK(trail.plan(8100, player, actor));
    if (first) actor = *first;
    const auto next = trail.plan(8500, player, actor);
    CHECK(next && next->x == 10 && next->z == 7);
    if (next) actor = *next;
    CHECK(!trail.plan(9000, player, actor));
    walk_line(40, 0, .25f);
    for (uint64_t game = 10000; game < 250000; game += 2000)
        if (auto leg = trail.plan(game, player, actor)) trail.sent(game, actor, *leg);
    CHECK(trail.attempts() == w::Trail::max_attempts);
    CHECK(!trail.plan(250001, player, actor));
    actor.z -= 2;
    CHECK(trail.plan(250001, player, actor).why == w::Outcome::Blocked);
    actor.z += 4;
    CHECK(trail.plan(250001, player, actor));
    // Abrupt relocation, a cliff, stale frame and invalid positions sever continuity.
    walk_line(1, 15, 0);
    CHECK(trail.size() == 1 && !trail.plan(255000, player, actor));
    walk_line(24, .25f, 0);
    walk_line(1, .2f, 0, -6);
    CHECK(trail.size() == 1);
    walk_line(40, .25f, 0);
    const auto length = trail.size();
    CHECK(trail.sample(pc + 2000, player) && trail.size() == length);
    CHECK(!trail.sample(pc, player) && !trail.size());
    CHECK(!trail.sample(pc, {0, 0, nan}));
    trail = {}; // fresh wheel after the stalled sequence
    walk_line(1200, 0, .25f);
    CHECK(trail.size() == 256);
    CHECK(!trail.plan(261000, player, actor));
    actor = player;
    actor.z -= 32;
    CHECK(trail.plan(261000, player, actor));
    trail.break_path();
    CHECK(!trail.plan(261001, player, actor));

    // At Luke's second idle observation the gap was 5.83 with four
    // stored player points. The old 3.25 buffer ruled out the next step.
    {
        w::Trail early;
        const w::Point here{-1.8f,0,0}, ahead{4.03f,0,0};
        for (int i=0; i<4; ++i) CHECK(early.sample(100+150*i,{1.15f*i,0,0}));
        const auto leg = early.plan(1000,ahead,here);
        CHECK(leg && leg->x > 0 && w::flat(*leg,ahead) >= w::Trail::stop);
        CHECK(early.plan(1000,{2.9f,0,0},here));
        CHECK(early.plan(1000,{2.4f,0,0},here).why == w::Outcome::Near);
    }

    // Straight travel amortizes the native start over more distance.
    // A turn and a reversal cannot be shortened into one extended leg.
    for (int route=0; route<3; ++route) {
        w::Trail line;
        w::Point head{};
        for (int i=0; i<=33; ++i) {
            const float x = float(i);
            head = i<=12 || route==0 ? w::Point{x,0,0} :
                route==1 ? w::Point{12,0,x-12} : w::Point{24-x,0,0};
            CHECK(line.sample(100+120*i,head));
        }
        const auto leg = line.plan(4000,head,{});
        CHECK(leg);
        if (!leg) continue;
        if (route==0) {
            CHECK(leg.route==w::Route::CatchUp && leg->x==26);
            line.sent(4000,{},*leg,leg.route);
            CHECK(line.plan(4750,head,{}).why==w::Outcome::Backoff);
            CHECK(line.plan(4015,head,*leg).why==w::Outcome::Backoff);
            CHECK(line.plan(4016,head,*leg));
        } else if (route==1) {
            CHECK(leg.route==w::Route::Normal && leg->x==12 && leg->z==0);
        } else CHECK(leg->x<0 && leg->x>head.x);
    }

    // The sprint went from 56 to 80 units while the last leg was
    // still active. Exercise both a redirect and resuming from idle.
    {
        w::Trail sprint;
        const auto add=[&](int from, int last) {
            for (int i=from;i<=last;++i) CHECK(sprint.sample(100+100*i,{float(i),0,0}));
        };
        add(0,56);
        const auto first=sprint.plan(10000,{56,0,0},{});
        CHECK(first && first.route==w::Route::CatchUp && first->x==26);
        sprint.sent(10000,{},first.target,first.route);
        add(57,100);
        CHECK(sprint.plan(14000,{100,0,0},{}).why==w::Outcome::Far); // no observed progress
        sprint.progress({20,0,0});
        const auto next=sprint.extend(10031,{100,0,0},{20,0,0},w::Pace::Run);
        CHECK(next && next.route==w::Route::CatchUp && next->x==46);
        CHECK(w::pace_for(80,26,next.route,w::Pace::Run)==w::Pace::Sprint);
        sprint.progress(first.target);
        CHECK(sprint.plan(16000,{100,0,0},{26,0,4}).why==w::Outcome::Far);
        auto idle=sprint.plan(16000,{100,0,0},first.target);
        CHECK(idle && idle->x==52);
        auto broken=sprint;
        broken.break_path();
        CHECK(broken.sample(15000,{100,0,0}));
        CHECK(broken.plan(16000,{100,0,0},first.target).why==w::Outcome::Far);
        add(101,200);
        CHECK(sprint.plan(20100,{200,0,0},first.target));
        add(201,300);
        CHECK(sprint.plan(30100,{300,0,0},first.target).why==w::Outcome::Far);
    }

    // Synthetic reproduction. Every ordinary point for the next 12
    // units initially increases the straight-line gap. An arrived hire
    // can step sideways once if a second leg would close the gap.
    for (int end : {16,25,27,33,61}) {
        w::Trail bend;
        uint64_t tick=100;
        w::Point head{};
        const auto trail_point=[&](float x,float z) {
            head={x,0,z};
            CHECK(bend.sample(tick+=150,head));
        };
        for (int i=-22;i<=3;++i) trail_point(float(i),0);
        w::Point here{-9,0,0};
        auto leg=bend.plan(tick,head,here);
        CHECK(leg && leg->x==0);
        if (!leg) continue;
        bend.sent(tick,here,*leg);
        here=*leg;
        bend.progress(here);
        for (int i=4;i<=12;++i) trail_point(float(i),0);
        for (int i=1;i<=20;++i) trail_point(12-0.60f*i,0.82f*i);
        for (int i=17;i<=end;++i) trail_point(0,float(i));
        const auto side=bend.plan(tick,head,here);
        CHECK(side && side.route==w::Route::Corner && side.no_gain>0);
        CHECK(bend.plan(tick,head,{-1,0,0}).why==w::Outcome::NoLeg);
        auto broken=bend;
        broken.break_path();
        CHECK(!broken.plan(tick,head,here));
        if (!side) continue;
        CHECK(side->x>0 && side->x<=8 && side->z==0);
        CHECK(w::distance(head,*side)<=w::distance(head,here)+1.25f);
        auto consecutive=bend;
        consecutive.sent(tick,{-9,0,0},here,w::Route::Corner);
        CHECK(consecutive.plan(tick+3000,head,here).why==w::Outcome::NoLeg);
        for (int i=0;i<12;++i) {
            const auto part=bend.plan(tick,head,here);
            if (!part) break;
            CHECK((part.route==w::Route::Corner)==(i==0));
            CHECK(w::flat(*part,head)>=w::Trail::stop);
            bend.sent(tick,here,*part,part.route);
            here=*part;
            bend.progress(here);
            tick+=3000;
        }
        CHECK(w::distance(here,head)<w::Trail::start);
    }

    // 1.1-unit samples give exactly two short and nine no-gain
    // candidates at the start of the bend, as in the stalled run.
    for (int width : {15, 27}) {
        w::Session turn;
        turn.start(signal.id);
        auto& line = turn.trail;
        uint64_t time = 0;
        w::Point head{}, here{};
        const auto add = [&](int x, int z) {
            head = {1.1f*x, 0.f, 1.1f*z};
            CHECK(line.sample(time+=140, head));
        };
        for (int i=-8; i<=0; ++i) add(i,0);
        line.sent(1000, {-8.8f,0,0}, here);
        line.progress(here);
        for (int i=1; i<=width; ++i) add(i,0);
        for (int i=1; i<=24; ++i) add(width,i);
        for (int i=width-1; i>=0; --i) add(i,24);
        auto leg = line.plan(4000,head,here);
        CHECK(leg.short_step == 2 && leg.no_gain == 9);
        if (width==15) {
            CHECK(leg && leg.route==w::Route::Detour && w::distance(head,*leg)>w::distance(head,here));
            for (int step=0; leg && step<12; ++step) {
                line.sent(4000+step*2500, here, *leg, leg.route);
                here=*leg;
                line.progress(here);
                leg=line.plan(6500+step*2500,head,here);
            }
            CHECK(w::distance(head,here) < w::Trail::start);
        } else {
            CHECK(leg.why==w::Outcome::NoLeg);
            auto miss = signal;
            for (int i=0; i<2; ++i) {
                CHECK(!turn.recover(miss));
                turn.finish(miss, leg.why, here, {});
                CHECK(!turn.recover(miss));
                miss.serial++;
                miss.game_ms+=2000;
            }
            CHECK(turn.recover(miss));
            leg=line.plan(miss.game_ms,head,here,false,turn.recover(miss));
            CHECK(leg && leg.route==w::Route::Rejoin && w::distance(head,*leg)<5.f);
            CHECK(!line.plan(miss.game_ms,head,here,true,true));
            turn.finish(miss, w::Outcome::Queued, here, leg.target, leg.route);
            CHECK(turn.no_leg == 0);
            line.break_path();
            CHECK(!line.plan(miss.game_ms+4000,head,here,false,true));
        }
    }

    w::Session session;
    session.start(signal.id);
    using O = w::Outcome;
    CHECK(!session.control(UINT16_MAX));
    CHECK(session.control(0) && session.control(0));
    CHECK(!session.control(3) && session.stopped && !session.ready(signal));
    CHECK(!session.control(0));
    session = {};
    session.start(signal.id);
    CHECK(session.control(3));
    CHECK(session.ready(signal));
    CHECK(session.finish(signal, O::Busy, {}, {}));
    CHECK(session.ready(signal) && !session.finish(signal, O::Busy, {}, {}));
    CHECK(session.finish(signal, O::Queued, actor, goal));
    CHECK(!session.ready(signal) && session.queued == 1 && session.trail.attempts() == 1);
    CHECK(!session.sample_due(signal.tick + 49) && session.sample_due(signal.tick + 50));
    ++session.queue_samples;
    CHECK(!session.sample_due(signal.tick + 199) && session.sample_due(signal.tick + 200));
    ++session.queue_samples;
    CHECK(!session.sample_due(signal.tick + 999) && session.sample_due(signal.tick + 1000));
    for (const uint64_t offset : {1800u,3000u,5000u}) {
        ++session.queue_samples;
        CHECK(!session.sample_due(signal.tick+offset-1) && session.sample_due(signal.tick+offset));
    }
    ++session.queue_samples;
    CHECK(!session.sample_due(signal.tick+6000));
    CHECK(!session.observe(signal.tick + 100, actor));
    CHECK(session.observe(signal.tick + 2500, actor));
    CHECK(!session.observe(signal.tick + 2600, actor) && session.closer == 0);
    CHECK(session.observe(signal.tick + 2700, goal) && session.closer == 1);
    CHECK(!session.observe(signal.tick + 2800, goal) && session.closer == 1);
    auto discontinuous = session;
    CHECK(discontinuous.continuous(signal.tick + 3000, actor));
    CHECK(!discontinuous.continuous(signal.tick + 3050, goal) && discontinuous.disabled);
    CHECK(!session.finish(signal, O::Queued, actor, goal));
    auto another = signal;
    ++another.serial;
    CHECK(session.finish(another, O::Combat, actor, {}));
    CHECK(!session.ready(another) && session.queued == 1);
    ++another.serial;
    CHECK(session.finish(another, O::Rejected, actor, {}));
    ++another.serial;
    CHECK(session.stopped && !session.ready(another));
    session.start({});
    session.start(another.id);
    CHECK(session.stopped && !session.ready(another));
    ++another.id.uid;
    session.start(another.id);
    CHECK(session.ready(another));
    CHECK(session.finish(another, O::Fault, actor, {}));
    session.start(signal.id);
    CHECK(session.disabled && !session.ready(signal));
}
