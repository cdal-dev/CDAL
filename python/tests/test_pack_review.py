"""Site pack reviews: recorded once, reused wherever the same code turns up, carried by comparing two builds."""

import json
import struct

import pytest

pytest.importorskip("capstone")
pytest.importorskip("numpy")

from cdal_tools import binfmt, cli, fixture, pack, pack_review, pe, sourcedb  # noqa: E402

OLD, NEW = 0, 1
CHANGED = fixture.PACK_FUNCTIONS["Changed"]
SITE = "Pack::Changed_call"


def _later(data: bytes, stamp: int = 0x6A2D0000) -> bytes:
    """The same game code in another exe: only the PE timestamp differs."""
    out = bytearray(data)
    struct.pack_into("<I", out, struct.unpack_from("<I", out, 0x3C)[0] + 8, stamp)
    return bytes(out)


@pytest.fixture
def signed(tmp_path, pack_images):
    """(pack folder, the reference exe, a later exe where `Changed` has other code, a third with that same code)."""
    def make(spec=None):
        root = tmp_path / "test-pack"
        root.mkdir()
        (root / "pack.json").write_text(json.dumps(spec or fixture.pack_spec()))
        third = tmp_path / "third.exe"
        third.write_bytes(_later(pack_images[1].read_bytes()))
        cli.main(["pack", "sign", str(root / "pack.json"), "--image", str(pack_images[0])])
        return root, pack_images[0], pack_images[1], third
    return make


def _update(root, image, build, *more):
    return cli.main(["pack", "update", str(root), "--image", str(image), "--build", build, *map(str, more)])


def _values(root, build):
    db = sourcedb.load(root / "db")
    return {db.by_id()[k].name: (v.value, v.status) for k, v in
            next(b for b in db.builds if b.build == build).values.items()}


def _forget_signature(root, name):
    """As after an update that changed the bytes the signature needs: it matches nowhere."""
    p = root / "db" / "symbols" / "pack.json"
    doc = json.loads(p.read_text())
    next(s for s in doc["symbols"] if s["name"] == name)["signatures"][0]["pattern"] = "DE AD BE EF DE AD BE EF DE AD"
    p.write_text(json.dumps(doc))


def _review(root, image, *more, note="Only the return value differs; the call is the same."):
    return cli.main(["pack", "review", str(root), "--image", str(image), "--note", note, *more])


def test_a_review_turns_the_site_on(signed, capsys):
    root, _, new, _ = signed()
    assert _update(root, new, "fixture-2.0") == 0
    assert SITE not in _values(root, "fixture-2.0")
    assert _review(root, new, "--site", SITE) == 0
    doc = json.loads((root / "reviews" / "fixture-2.0.json").read_text())
    (r,) = doc["reviews"]
    assert (r["site"], r["rva"], r["reviewed_on"]) == (SITE, hex(CHANGED[NEW] + 12).upper().replace("X", "x"), "fixture-2.0")
    assert "carried_from" not in r and r["code"]["function_offset"] == 12

    assert _update(root, new, "fixture-2.0") == 0
    assert _values(root, "fixture-2.0")[SITE] == (CHANGED[NEW] + 12, "verified")
    text = (root / "reports" / "fixture-2.0.md").read_text()
    assert "11/12 found" in text and "accepted by a review" in text and "Only the return value differs" in text
    f = binfmt.read((root / "dist" / "test-pack" / "test-pack-fixture-2.0.cdal").read_bytes())
    assert next(e for e in f.entries if e.name == SITE).status == "verified"


def test_the_same_code_on_another_build_needs_no_second_review(signed):
    root, _, new, third = signed()
    assert _review(root, new, "--site", SITE, "--build", "fixture-2.0") == 0
    assert _update(root, third, "fixture-3.0") == 0  # no older exe given: the code's fingerprint is enough
    assert _values(root, "fixture-3.0")[SITE] == (CHANGED[NEW] + 12, "verified")
    assert "reviewed on fixture-2.0" in (root / "reports" / "fixture-3.0.md").read_text()
    assert not (root / "reviews" / "fixture-3.0.json").exists()


def test_a_review_carries_when_the_signature_is_lost(signed, capsys):
    root, _, new, third = signed()
    assert _review(root, new, "--site", SITE, "--build", "fixture-2.0") == 0
    assert _update(root, new, "fixture-2.0") == 0
    _forget_signature(root, SITE)
    assert _update(root, third, "fixture-3.0") == 0
    assert SITE not in _values(root, "fixture-3.0")
    assert _update(root, third, "fixture-3.0", "--from-image", new) == 0
    assert _values(root, "fixture-3.0")[SITE] == (CHANGED[NEW] + 12, "verified")
    (r,) = json.loads((root / "reviews" / "fixture-3.0.json").read_text())["reviews"]
    assert r["carried_from"] == f"fixture-2.0 0x{CHANGED[NEW] + 12:X}" and r["reviewed_on"] == "fixture-2.0"
    assert r["note"].startswith("Only the return value")
    text = (root / "reports" / "fixture-3.0.md").read_text()
    assert "### Carried" in text and "carried from fixture-2.0" in text


def test_changed_code_is_shown_and_not_carried(signed):
    root, ref, new, _ = signed()
    assert _update(root, new, "fixture-2.0", "--from-image", ref) == 0
    assert SITE not in _values(root, "fixture-2.0") and not (root / "reviews").exists()
    text = (root / "reports" / "fixture-2.0.md").read_text()
    assert "~ 00001411 mov eax, edi" in text and "| 00001491 lea eax, [rdi + 1]" in text
    assert "= 0000140C call 0x1200 <Pack::Direct>" in text and "call 0x1240 <Pack::Direct>" in text
    assert "`Pack::Gone` (was `0x1500`): not found" in text


def test_another_constant_is_not_the_same_code(signed):
    """The fingerprint masks 64-bit constants (they can be addresses); the comparison of two builds reads them."""
    spec = fixture.pack_spec()
    decoy = fixture.PACK_FUNCTIONS["Decoy"]
    spec["sites"].append({"name": "Pack::Decoy", "rva": hex(decoy[OLD]), "kind": "function", "verify": "body"})
    root, ref, new, _ = signed(spec)  # no signature leads to it, so its address on the old build is put in by hand
    p = root / "db" / "builds" / "fixture-1.0.json"
    doc = json.loads(p.read_text())
    doc["values"][str(sourcedb.load(root / "db").by_name()["Pack::Decoy"].id)] = {"value": hex(decoy[OLD]), "status": "verified"}
    p.write_text(json.dumps(doc))
    img = bytearray(new.read_bytes())
    img[decoy[NEW] + 9] ^= 1  # the constant's last byte
    other = root.parent / "other.exe"
    other.write_bytes(img)
    assert _update(root, other, "fixture-2.0", "--from-image", ref) == 0
    assert "Pack::Decoy" not in _values(root, "fixture-2.0")
    assert "the constant 0x" in (root / "reports" / "fixture-2.0.md").read_text()


def test_a_short_function_needs_more_than_its_code(signed):
    """`Gone`'s bytes at another place are the only copy of its code, but a short function without a call to a known one
    can be any other that has come to look like it."""
    root, ref, new, _ = signed()
    img = bytearray(new.read_bytes())
    body = ref.read_bytes()[0x1500:0x150D]
    img[0x1420:0x1420 + len(body)] = body  # between two functions: a free place in the new exe
    at = struct.unpack_from("<II", img, struct.unpack_from("<I", img, 0x3C)[0] + 24 + 112 + 3 * 8)
    rows = [struct.unpack_from("<III", img, at[0] + 12 * i) for i in range(at[1] // 12)] + [(0x1420, 0x142D, 0x27F0)]
    for i, row in enumerate(sorted(rows)):
        struct.pack_into("<III", img, at[0] + 12 * i, *row)
    struct.pack_into("<I", img, struct.unpack_from("<I", img, 0x3C)[0] + 24 + 112 + 3 * 8 + 4, 12 * len(rows))
    other = root.parent / "other.exe"
    other.write_bytes(_later(bytes(img), 0x6A2E0000))
    _forget_signature(root, "Pack::Gone")
    assert _update(root, other, "fixture-4.0", "--from-image", ref) == 0
    assert "Pack::Gone" not in _values(root, "fixture-4.0")
    assert "too short to tell" in (root / "reports" / "fixture-4.0.md").read_text()


def test_a_review_that_does_not_fit_is_not_used(signed):
    root, _, new, _ = signed()
    assert _review(root, new, "--site", SITE, "--build", "fixture-2.0") == 0
    p = root / "reviews" / "fixture-2.0.json"
    doc = json.loads(p.read_text())
    doc["reviews"][0]["code"]["masked_sha256"] = "0" * 64
    doc["reviews"].append({"site": "Pack::Never", "rva": "0x1100", "note": "x"})
    p.write_text(json.dumps(doc))
    assert _update(root, new, "fixture-2.0") == 0
    assert SITE not in _values(root, "fixture-2.0")
    text = (root / "reports" / "fixture-2.0.md").read_text()
    assert "isn't the code its review was recorded for" in text and "no such site" in text
    doc["reviews"].append(dict(doc["reviews"][0]))
    p.write_text(json.dumps(doc))
    with pytest.raises(pack.PackError, match="listed twice"):
        pack.resolve(root / "db", pe.load_image(new))


def test_your_review_wins_over_an_unchecked_signature_and_a_carried_one_does_not(signed):
    root, _, new, _ = signed()
    img = pe.load_image(new)
    dup1, dup2 = fixture.PACK_FUNCTIONS["Dup1"][NEW], fixture.PACK_FUNCTIONS["Dup2"][NEW]
    assert _review(root, new, "--site", f"Pack::Dup1=0x{dup2:X}", "--build", "fixture-2.0") == 0
    sid = sourcedb.load(root / "db").by_name()["Pack::Dup1"].id
    res = pack.resolve(root / "db", img)
    assert res.reviewed[sid] == dup2 and any(f"your review's 0x{dup2:X} is used" in n for n in res.notes)
    f = pack_review.file_for(root, img, "fixture-2.0")
    f.reviews["Pack::Dup1"].carried_from = "fixture-1.0 0x1700"
    pack_review.save(root, f)
    res = pack.resolve(root / "db", img)
    assert res.found[sid] == dup1 and any("Check which one is right" in n for n in res.notes)
    # Code the signature found unchanged since the reference build beats both.
    assert _review(root, new, "--site", f"Pack::LoadGlobal=0x{dup2:X}") == 0
    sid = sourcedb.load(root / "db").by_name()["Pack::LoadGlobal"].id
    assert pack.resolve(root / "db", img).verified[sid] == fixture.PACK_FUNCTIONS["LoadGlobal"][NEW]


@pytest.mark.parametrize("site, message", [
    ("Pack::Nothing", "no site Pack::Nothing"),
    ("Pack::Gone", "give its address"),
    ("Pack::Gone=1500", "is in no function|isn't the start"),
    (f"{SITE}=0x148D", "not the start of an instruction"),
    ("Pack::Direct=0x1241", "isn't the start of a function"),
    ("Pack::sGlobal=0x99999999", "outside the exe"),
    (f"{SITE}=here", "in hex"),
])
def test_review_refuses_what_it_cannot_check(signed, capsys, site, message):
    import re
    root, _, new, _ = signed()
    assert _review(root, new, "--site", site) == 1
    assert re.search(message, capsys.readouterr().err)
    assert not (root / "reviews").exists()


def test_review_needs_a_note(signed, capsys):
    root, _, new, _ = signed()
    assert _review(root, new, "--site", SITE, note="  ") == 1
    assert "--note is empty" in capsys.readouterr().err


def test_comparing_with_a_build_the_pack_does_not_know_keeps_the_rest(signed, capsys):
    root, _, new, third = signed()
    assert _update(root, new, "fixture-2.0", "--from-image", third) == 0
    text = (root / "reports" / "fixture-2.0.md").read_text()
    assert "10/12 found" in text and "Not compared with an older game version" in text
    assert len(_values(root, "fixture-2.0")) == 10


def test_diff_shows_both_builds(signed, capsys, tmp_path):
    root, ref, new, _ = signed()
    out = tmp_path / "diff.txt"
    args = ["pack", "diff", str(root), "--from-image", str(ref), "--image", str(new), "--site", SITE]
    assert cli.main([*args, "-o", str(out)]) == 0
    text = out.read_text()
    assert "0x1400 on fixture-1.0, 0x1480 on the new build" in text and "8 of 9 lines are the same" in text
    assert "mov qword ptr [rsp + 8], rbx" not in text  # far from the change
    assert cli.main([*args, "--all"]) == 0
    assert "mov qword ptr [rsp + 8], rbx" in capsys.readouterr().out
    assert cli.main([*args[:-1], "Pack::Direct", "--site", "Pack::LoadGlobal"]) == 0
    assert capsys.readouterr().out.count("the same code") == 2
    assert cli.main([*args[:-1], "Pack::sGlobal"]) == 1
    assert "only code can be shown" in capsys.readouterr().err


def test_rebase_sets_the_reviews_aside(signed):
    """They were about the old reference build's code. On the new reference build that code is the reference."""
    root, _, new, _ = signed()
    assert _review(root, new, "--site", SITE, "--build", "fixture-2.0") == 0
    assert _update(root, new, "fixture-2.0", "--rebase") == 1  # Gone still needs a new address
    assert not (root / "reviews").exists() and (root / "reviews-fixture-1.0" / "fixture-2.0.json").exists()
    site = next(s for s in json.loads((root / "pack.json").read_text())["sites"] if s["name"] == SITE)
    assert int(site["rva"], 16) == CHANGED[NEW] + 12 and "todo" not in site


def test_an_old_fingerprint_does_not_vouch_for_a_part_it_never_read(signed):
    """Before parts were counted, only a function's first range was hashed: a site in another one is not verified."""
    root, _, new, _ = signed()
    p = root / "db" / "fingerprints.json"
    doc = json.loads(p.read_text())
    sid = sourcedb.load(root / "db").by_name()["Pack::CallsDirect_call"].id
    fp = doc["sites"][str(sid)]
    del fp["parts"]
    p.write_text(json.dumps(doc))
    res = pack.resolve(root / "db", pe.load_image(new))
    assert sid in res.verified and not res.notes  # inside the range that was hashed
    # The same entry for a site past that range: the signature finds it, and nothing checked its code.
    fp["function_offset"] += 0x40
    p.write_text(json.dumps(doc))
    s = root / "db" / "symbols" / "pack.json"
    sym = json.loads(s.read_text())
    next(x for x in sym["symbols"] if x["id"] == sid)["signatures"][0]["ops"] = ["add 0x47"]
    s.write_text(json.dumps(sym))
    res = pack.resolve(root / "db", pe.load_image(new))
    assert sid in res.found and "sign the pack again" in res.notes[0]
