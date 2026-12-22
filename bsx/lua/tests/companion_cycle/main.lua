-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Fixture for bsx-lua-run --mock-world only. Never deploy with the inspector.
local api = game.companions
local stage, number, assignment = 1, "12345678901234567890", 42
bsx.on("frame", function()
    if stage > 4 then return end
    local entry = api.get(1002)
    if not entry then return end
    assert(entry.actor_verified and entry.character_key == 2010 and entry.mercenary_no == number)
    assert(entry.eligible and entry.assignment == assignment)
    local op = ({api.join, api.standby, api.follow, api.release})[stage]
    local ticket = assert(op(stage == 4 and number or 1002))
    assert(api.result(ticket) == "observed")
    local after = assert(api.get(number))
    assert(after.accompanying == (stage ~= 4) and after.assignment == assignment)
    local snapshot = assert(api.list())
    assert(#snapshot.active == (stage == 4 and 0 or 2))
    assert(#snapshot.called_keys == 0 and #snapshot.support_hires == 0 and after.occupation_mask == 32)
    if stage < 4 then
        assert(snapshot.active[1].actor_key == snapshot.owner_key and not snapshot.active[1].mercenary_no)
        assert(snapshot.active[2].mercenary_no == number)
        assert(after.accompany_type == (stage == 2 and 1 or 2))
    end
    if stage == 4 then bsx.log("same hire and original assignment") end
    stage = stage + 1
end)
