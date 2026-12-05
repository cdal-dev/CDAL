//! Odd inputs a real author's folder can hold: every reader must give a result or a plain error, never panic.

use std::path::{Path, PathBuf};

use studio_core::catalog::{Catalog, Filter};
use studio_core::{autoport, check, enroll, features, plan, scaffold, scan};

fn tmp(name: &str) -> PathBuf {
    let d = std::env::temp_dir().join(format!("studio-robust-{name}-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&d);
    std::fs::create_dir_all(&d).unwrap();
    d
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
}

/// Runs every reader the window uses on `dir`.
fn everything(cat: &Catalog, dir: &Path) {
    if let Ok(rep) = scan::scan(cat, dir, false) {
        let _ = scan::to_markdown(&rep, cat);
        let fs = plan::findings(cat, &rep);
        let feats = plan::auto_features(&fs);
        let _ = plan::render(
            cat,
            &rep,
            &plan::Plan {
                mod_name: "Odd \"Mod\" \\ <x>".into(),
                author: String::new(),
                sdk: String::new(),
                features: feats,
                parts: vec![],
            },
        );
    }
    if let Ok(rep) = scan::scan(cat, dir, false) {
        let fs = plan::findings_linked(cat, &rep, dir);
        let p = plan::Plan {
            mod_name: "Odd".into(),
            author: String::new(),
            sdk: "C:\\sdk".into(),
            features: plan::auto_features(&fs),
            parts: vec![],
        };
        if let Ok((wc, _)) = autoport::start(cat, &rep, &p, dir) {
            let _ = autoport::todos_for(cat, &wc.folder);
            let _ = std::fs::remove_dir_all(&wc.folder);
        }
    }
    let _ = scan::scan(cat, dir, true);
    let _ = check::run(cat, dir);
    let _ = studio_core::lastrun::read(dir, None);
    if let Ok(f) = features::read(cat, dir) {
        let m = enroll::Mod {
            name: "x".into(),
            author: "y".into(),
            features: f.features,
            ..Default::default()
        };
        let _ = enroll::validate(cat, &enroll::slug(&m.name), &m);
        let _ = enroll::statuses(cat, &m);
        let _ = enroll::to_json(&m);
    }
}

#[test]
fn odd_files_never_panic() {
    let cat = Catalog::embedded().unwrap();
    let d = tmp("odd");
    let sig = cat.ids.iter().find(|i| !i.signatures.is_empty()).unwrap().signatures[0]
        .pattern
        .clone();
    let files: Vec<(&str, Vec<u8>)> = vec![
        ("empty.cpp", vec![]),
        ("binary.cpp", (0..=255u8).cycle().take(9000).collect()),
        (
            "bad-utf8.h",
            b"const char* p = \"48 8B \xff\xfe 05\";\n\xc3\x28 MH_CreateHook(\n".to_vec(),
        ),
        (
            "bom.cpp",
            b"\xef\xbb\xbfBOOL WINAPI DllMain(HMODULE, DWORD r, LPVOID) { return TRUE; }".to_vec(),
        ),
        (
            "one-long-line.cpp",
            format!("auto s = \"{}\";", "48 8B ?? ".repeat(4_000)).into_bytes(),
        ),
        (
            "unclosed.cpp",
            b"cdal::require({cdal::ids::WorldSystem::sInstance, \nauto x = R\"(".to_vec(),
        ),
        (
            "crlf.cpp",
            format!("// Feature\r\ncdal::require({{cdal::ids::WorldSystem::sInstance}});\r\nconst char* s = \"{sig}\";\r\n")
                .into_bytes(),
        ),
        ("only-cr.c", b"int a;\rconst char* s = \"48 8B 05 ?? ?? ?? ??\";\r".to_vec()),
        (
            "weird name \u{e9}\u{4e2d}.cpp",
            b"VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);".to_vec(),
        ),
        ("deep/a/b/c/d/e/f/g/h/i/j/k.cpp", b"uintptr_t base = 0x140000000;".to_vec()),
        ("script.json.bak", b"{".to_vec()),
    ];
    for (n, b) in &files {
        let p = d.join(n);
        std::fs::create_dir_all(p.parent().unwrap()).unwrap();
        std::fs::write(p, b).unwrap();
    }
    #[cfg(unix)]
    std::os::unix::fs::symlink(&d, d.join("loop")).unwrap();
    everything(&cat, &d);
    // One file on its own, too.
    everything(&cat, &d.join("crlf.cpp"));
    std::fs::remove_dir_all(&d).ok();
}

#[test]
fn random_sources_never_panic() {
    let cat = Catalog::embedded().unwrap();
    let words = [
        "cdal::require({",
        "cdal::ids::",
        "WorldSystem::sInstance",
        "}",
        "CDAL_ID_WorldSystem_sInstance",
        "\"48 8B 05 ?? ?? ?? ??\"",
        "MH_CreateHook(",
        "DllMain",
        "GetModuleHandleA(\"CrimsonDesert.exe\")",
        "0x6D69190",
        "//",
        "/*",
        "*/",
        "\n",
        "\r\n",
        "{",
        "\"",
        "\\",
        "??",
        " ",
        "CDAL_SHARED",
        "cdal.lib",
        "cdal::hooks::FunctionHook",
        "cdal::init()",
        "R\"(",
    ];
    let mut r = Rng(0xD1B54A32D192ED03);
    for round in 0..40 {
        let d = tmp(&format!("rand{round}"));
        for f in 0..4 {
            let mut s = String::new();
            for _ in 0..(r.next() % 400) {
                s.push_str(words[(r.next() % words.len() as u64) as usize]);
            }
            std::fs::write(d.join(format!("f{f}.cpp")), s).unwrap();
        }
        everything(&cat, &d);
        std::fs::remove_dir_all(&d).ok();
    }
}

#[test]
fn damaged_script_json_is_an_error_not_a_panic() {
    let cat = Catalog::embedded().unwrap();
    for (i, body) in [
        "",
        "{",
        "[]",
        "{\"name\": 5}",
        "{\"name\": \"\", \"version\": \"1\"}",
        "{\"name\": \"x\", \"version\": \"1\", \"needs_ids\": [1, 2]}",
        "{\"name\": \"x\", \"version\": \"1\", \"needs_ids\": [\"NoSuch::Id\", \"WorldSystem::sInstance\"]}",
        "\u{feff}{\"name\": \"x\", \"version\": \"1\"}",
    ]
    .iter()
    .enumerate()
    {
        let d = tmp(&format!("script{i}"));
        std::fs::write(d.join("script.json"), body).unwrap();
        std::fs::write(d.join("main.lua"), "local x = 1").unwrap();
        everything(&cat, &d);
        std::fs::remove_dir_all(&d).ok();
    }
}

#[test]
fn missing_and_odd_paths_are_errors() {
    let cat = Catalog::embedded().unwrap();
    let nowhere = Path::new("/no/such/folder/for/studio");
    assert!(scan::scan(&cat, nowhere, false).map(|r| r.files).unwrap_or(0) == 0);
    let _ = check::run(&cat, nowhere);
    let _ = features::read(&cat, nowhere);
    assert!(Catalog::load(nowhere).is_err());
    let d = tmp("cat");
    std::fs::write(d.join("ids.json"), "{\"ids\": 5}").unwrap();
    assert!(Catalog::load(&d.join("ids.json")).is_err());
    std::fs::write(d.join("ids.json"), "not json").unwrap();
    assert!(Catalog::load(&d).is_err());
    std::fs::remove_dir_all(&d).ok();
}

#[test]
fn search_takes_any_query() {
    let cat = Catalog::embedded().unwrap();
    let mut r = Rng(0x9E3779B97F4A7C15);
    let f = Filter::default();
    for q in [
        "",
        " ",
        "::",
        "0x",
        "99999999999999999999",
        "\u{0}",
        "((((",
        "*",
        "ÅÄÖ 中文",
        "id:10",
        "-1",
    ] {
        let _ = cat.search(q, &f, 50);
    }
    for _ in 0..500 {
        let q: String = (0..(r.next() % 30))
            .map(|_| char::from_u32((r.next() % 0x2FFF) as u32).unwrap_or('x'))
            .collect();
        let _ = cat.search(&q, &f, 50);
    }
}

#[test]
fn new_projects_take_odd_names() {
    for name in [
        "A",
        "Ünïcödé Mod 中文",
        "Mod \"quoted\" \\ back",
        "../../escape",
        "   spaced   ",
        "con",
        "a/b",
    ] {
        for flavor in [scaffold::Flavor::Cpp, scaffold::Flavor::Bsx, scaffold::Flavor::Lua] {
            let d = tmp("new");
            let o = scaffold::Options {
                flavor,
                name: name.into(),
                author: "me".into(),
                parent: d.clone(),
                sdk: None,
                template: None,
                features: None,
            };
            if let Ok(c) = scaffold::create(&o) {
                // The project lands inside the chosen folder, whatever the name.
                assert!(Path::new(&c.folder).starts_with(&d), "{name}: {}", c.folder);
            }
            std::fs::remove_dir_all(&d).ok();
        }
    }
}

#[test]
fn any_file_given_as_a_built_mod_is_a_result_or_an_error() {
    let cat = Catalog::embedded().unwrap();
    let d = tmp("asi");
    let mut r = Rng(0xA5A5_5A5A_1234_9876);
    for round in 0..200 {
        let len = (r.next() % 20_000) as usize;
        let mut b: Vec<u8> = (0..len).map(|_| r.next() as u8).collect();
        if round % 2 == 0 && b.len() > 0x200 {
            b[0..2].copy_from_slice(b"MZ");
            b[0x3C..0x40].copy_from_slice(&0x80u32.to_le_bytes());
            b[0x80..0x84].copy_from_slice(b"PE\0\0");
        }
        let p = d.join(format!("m{round}.asi"));
        std::fs::write(&p, &b).unwrap();
        let _ = studio_core::inspect::inspect(&cat, &p);
    }
    assert!(
        studio_core::inspect::inspect(&cat, &d).is_err(),
        "a folder is not a built mod"
    );
    assert!(studio_core::inspect::inspect(&cat, &d.join("missing.asi")).is_err());
    std::fs::remove_dir_all(&d).ok();
}

/// "Set it up for me" on a small mod: the copy gets the start-up, the process check and the build lines, the
/// original is untouched, and moving the one hook ticks its item off.
#[test]
fn setup_ports_a_small_mod() {
    let cat = Catalog::embedded().unwrap();
    let d = tmp("setup").join("TinyMod");
    std::fs::create_dir_all(d.join("src")).unwrap();
    let id = cat
        .ids
        .iter()
        .find(|i| i.kind == "code" && !i.retired && !i.signatures.is_empty())
        .unwrap();
    let sig = id.signatures[0].pattern.clone();
    std::fs::write(
        d.join("CMakeLists.txt"),
        "project(tiny)\nadd_library(tiny SHARED src/dllmain.cpp src/hooks.cpp)\n",
    )
    .unwrap();
    std::fs::write(
        d.join("src/dllmain.cpp"),
        "#include <Windows.h>\nBOOL APIENTRY DllMain(HMODULE m, DWORD why, LPVOID) {\n    if (why == DLL_PROCESS_ATTACH) Start();\n    return TRUE;\n}\n",
    )
    .unwrap();
    let hooks = format!(
        "uintptr_t ScanForIt() {{\n    return Find(\"{sig}\");\n}}\nbool InstallIt() {{\n    const uintptr_t t = ScanForIt();\n    auto r = SafetyHookMid::create(reinterpret_cast<void*>(t), OnIt);\n    return true;\n}}\n"
    );
    std::fs::write(d.join("src/hooks.cpp"), &hooks).unwrap();
    let before = std::fs::read_to_string(d.join("src/dllmain.cpp")).unwrap();

    let rep = scan::scan(&cat, &d, false).unwrap();
    let fs = plan::findings_linked(&cat, &rep, &d);
    let p = plan::Plan {
        mod_name: "Tiny".into(),
        author: String::new(),
        sdk: "C:\\sdk".into(),
        features: plan::auto_features(&fs),
        parts: vec![],
    };
    let (wc, saved) = autoport::start(&cat, &rep, &p, &d).unwrap();
    assert!(saved.steps.iter().all(|s| s.done), "{:?}", saved.steps);
    assert_eq!(
        std::fs::read_to_string(d.join("src/dllmain.cpp")).unwrap(),
        before,
        "the original is untouched"
    );
    assert!(wc.folder.join("src/cdal_port.cpp").is_file());
    assert!(std::fs::read_to_string(wc.folder.join("src/dllmain.cpp"))
        .unwrap()
        .contains("cdal_port::in_game_process()"));
    assert!(std::fs::read_to_string(wc.folder.join("CMakeLists.txt"))
        .unwrap()
        .contains("target_sources(tiny PRIVATE src/cdal_port.cpp)"));

    let (_, list) = autoport::todos_for(&cat, &wc.folder).unwrap();
    let hook = list.iter().find(|t| t.group == "hook").expect("one hook item");
    assert_eq!(hook.ids, vec![id.name.clone()]);
    assert!(hook.code.contains(&format!("cdal::ids::{}", id.short_cpp())));
    assert!(!hook.done);

    // The author moves it: the old call and the pattern go.
    std::fs::write(wc.folder.join("src/hooks.cpp"), "bool InstallIt() {\n    return true;\n}\n").unwrap();
    let (_, list) = autoport::todos_for(&cat, &wc.folder).unwrap();
    assert!(list.iter().find(|t| t.group == "hook").unwrap().done);
    // No hook call is left and the build names no hook library, so the clean-up ticks off too...
    assert!(list.iter().find(|t| t.group == "cleanup").unwrap().done);
    // ...but not while the build still links one.
    let cmake = wc.folder.join("CMakeLists.txt");
    let with_lib = std::fs::read_to_string(&cmake).unwrap() + "target_link_libraries(tiny PRIVATE safetyhook)\n";
    std::fs::write(&cmake, with_lib).unwrap();
    let (_, list) = autoport::todos_for(&cat, &wc.folder).unwrap();
    assert!(!list.iter().find(|t| t.group == "cleanup").unwrap().done);
    let _ = std::fs::remove_dir_all(d.parent().unwrap());
}

#[test]
fn a_retired_pattern_is_gone_with_cdal_s_note() {
    let cat = Catalog::embedded().unwrap();
    let d = tmp("gone").join("GoneMod");
    std::fs::create_dir_all(d.join("src")).unwrap();
    std::fs::write(
        d.join("src/dllmain.cpp"),
        "#include <Windows.h>\nBOOL APIENTRY DllMain(HMODULE m, DWORD why, LPVOID) { return TRUE; }\n",
    )
    .unwrap();
    std::fs::write(
        d.join("src/hooks.cpp"),
        "uintptr_t ScanForItemGain() {\n    return Find(\"49 01 4C 38 10\");\n}\nbool InstallItemGain() {\n    const uintptr_t t = ScanForItemGain();\n    auto r = SafetyHookMid::create(reinterpret_cast<void*>(t), OnGain);\n    return true;\n}\n",
    )
    .unwrap();
    let rep = scan::scan(&cat, &d, false).unwrap();
    let fs = plan::findings_linked(&cat, &rep, &d);
    let p = plan::Plan {
        mod_name: "Gone".into(),
        author: String::new(),
        sdk: "C:\\sdk".into(),
        features: plan::auto_features(&fs),
        parts: vec![],
    };
    let (wc, _) = autoport::start(&cat, &rep, &p, &d).unwrap();
    let (_, list) = autoport::todos_for(&cat, &wc.folder).unwrap();
    let gone = list
        .iter()
        .find(|t| t.group == "gone")
        .expect("the hook is gone from the game");
    // ID 21's note names Inventory::InsertIntoHolder (146) and Inventory::GetItemCount (168) instead, and,
    // since the sixth mod review, its successors 816, 1103 and 1362.
    assert_eq!(
        gone.ids,
        vec![
            "Inventory::AddItemCount_Hook".to_string(),
            "Inventory::InsertIntoHolder".to_string(),
            "Inventory::GetItemCount".to_string(),
            "InventoryBucket::WriteOrMergeItem".to_string(),
            "ItemValue::AdjustAmount".to_string(),
            "ItemValue::AdjustAmountStore".to_string()
        ]
    );
    assert_eq!(gone.fix, "replace");
    assert!(gone.code.contains("cdal::ids::Inventory::InsertIntoHolder"), "{}", gone.code);
    assert!(gone.code.contains("MidHook"), "{}", gone.code);
    assert!(gone.note.contains("146"), "{}", gone.note);
    assert!(gone
        .url
        .starts_with("https://github.com/cdal-dev/CDAL/issues/new?template=request-id.yml"));
    // An ID with no replacement gets the request steps instead.
    assert!(autoport::replacements(&cat, "AffinityRecord::PrepareCommit_Hook").is_empty());
    let _ = std::fs::remove_dir_all(d.parent().unwrap());
}
