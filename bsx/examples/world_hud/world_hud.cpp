// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Native World HUD: sample C++ BSX API 3 plugin consuming BSX.Overlay.UI/1, BSX.World/1,
// and BSX.Locale/1 (with automatic fallback to ENG on older BSX.asi without BSX.Locale/1).
// Build as target `world_hud` and copy world_hud.dll into <game>/bin64/BSX/plugins.
#include <bsx/bsx.h>
#include <bsx/locale.h>
#include <bsx/ui.h>
#include <bsx/world.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

struct Strings {
    const char* code;
    const char* title;
    const char* pos;
    const char* waiting;
    const char* unavailable;
    const char* yaw;
    const char* hp;
    const char* actors;
    const char* zone;
    const char* row;
    const char* zone_town;
    const char* zone_safe;
    const char* zone_combat;
    const char* zone_open;
    const char* heal_button;
    const char* hp_read_err;
    const char* hp_full;
    const char* heal_queued;
    const char* heal_blocked;
};

// All 15 canonical Crimson Desert game text languages. Hex escapes keep identical UTF-8 bytes
// independent of compiler source codepage. Index 0 ("ENG") is the fallback table.
constexpr Strings kStrings[15] = {
    {"ENG", "Native World HUD", "Pos", "waiting for world", "unavailable", "yaw", "HP", "Actors", "Zone", "Row", "town", "safe", "combat", "open", "Full Heal (Native)", "HP read unavailable", "HP already full", "Native heal queued", "Heal blocked"},
    {"GER", "Natives Welt-HUD", "Pos", "Warte auf Welt", "nicht verf\xC3\xBCgbar", "Gier", "LP", "Akteure", "Zone", "Zeile", "Stadt", "sicher", "Kampf", "offen", "Vollheilung (Nativ)", "LP nicht lesbar", "LP bereits voll", "Native Heilung eingereiht", "Heilung blockiert"},
    {"FRE", "HUD Monde Natif", "Pos", "en attente du monde", "indisponible", "lacet", "PV", "Acteurs", "Zone", "Ligne", "ville", "s\xC3\xBBr", "combat", "ouvert", "Soin complet (Natif)", "Lecture PV indisponible", "PV d\xC3\xA9j\xC3\xA0 au max", "Soin natif en file", "Soin bloqu\xC3\xA9"},
    {"SPA-ES", "HUD de Mundo Nativo", "Pos", "esperando al mundo", "no disponible", "gui\xC3\xB1" "ada", "PS", "Actores", "Zona", "Fila", "ciudad", "segura", "combate", "abierta", "Curaci\xC3\xB3n total (Nativo)", "Lectura de PS no disponible", "PS ya al m\xC3\xA1ximo", "Curaci\xC3\xB3n nativa en cola", "Curaci\xC3\xB3n bloqueada"},
    {"SPA-MX", "HUD de Mundo Nativo", "Pos", "esperando el mundo", "no disponible", "giro", "PS", "Actores", "Zona", "Fila", "pueblo", "segura", "combate", "abierta", "Curaci\xC3\xB3n total (Nativo)", "Lectura de PS no disponible", "PS ya al m\xC3\xA1ximo", "Curaci\xC3\xB3n nativa en cola", "Curaci\xC3\xB3n bloqueada"},
    {"ITA", "HUD Mondo Nativo", "Pos", "in attesa del mondo", "non disponibile", "imbardata", "PS", "Attori", "Zona", "Riga", "citt\xC3\xA0", "sicura", "combattimento", "aperta", "Cura completa (Nativo)", "Lettura PS non disponibile", "PS gi\xC3\xA0 al massimo", "Cura nativa in coda", "Cura bloccata"},
    {"POL", "Natywny HUD \xC5\x9Bwiata", "Poz", "oczekiwanie na \xC5\x9Bwiat", "niedost\xC4\x99pna", "kurs", "P\xC5\xBB", "Aktorzy", "Strefa", "Wiersz", "miasto", "bezpieczna", "walka", "otwarta", "Pe\xC5\x82ne leczenie (Natywne)", "Odczyt P\xC5\xBB niedost\xC4\x99pny", "P\xC5\xBB ju\xC5\xBC pe\xC5\x82ne", "Natywne leczenie w kolejce", "Leczenie zablokowane"},
    {"POR-BR", "HUD de Mundo Nativo", "Pos", "aguardando mundo", "indispon\xC3\xADvel", "guinada", "PV", "Atores", "Zona", "Linha", "cidade", "segura", "combate", "aberta", "Cura total (Nativo)", "Leitura de PV indispon\xC3\xADvel", "PV j\xC3\xA1 cheio", "Cura nativa na fila", "Cura bloqueada"},
    {"RUS", "\xD0\x9D\xD0\xB0\xD1\x82\xD0\xB8\xD0\xB2\xD0\xBD\xD1\x8B\xD0\xB9 HUD \xD0\xBC\xD0\xB8\xD1\x80\xD0\xB0", "\xD0\x9F\xD0\xBE\xD0\xB7", "\xD0\xBE\xD0\xB6\xD0\xB8\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xBC\xD0\xB8\xD1\x80\xD0\xB0", "\xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xBD\xD0\xBE", "\xD1\x80\xD1\x8B\xD1\x81\xD0\xBA", "HP", "\xD0\x90\xD0\xBA\xD1\x82\xD0\xBE\xD1\x80\xD1\x8B", "\xD0\x97\xD0\xBE\xD0\xBD\xD0\xB0", "\xD0\xA1\xD1\x82\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0", "\xD0\xB3\xD0\xBE\xD1\x80\xD0\xBE\xD0\xB4", "\xD0\xB1\xD0\xB5\xD0\xB7\xD0\xBE\xD0\xBF\xD0\xB0\xD1\x81\xD0\xBD\xD0\xBE", "\xD0\xB1\xD0\xBE\xD0\xB9", "\xD0\xBE\xD1\x82\xD0\xBA\xD1\x80\xD1\x8B\xD1\x82\xD0\xBE", "\xD0\x9F\xD0\xBE\xD0\xBB\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xBB\xD0\xB5\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5", "\xD0\xA7\xD1\x82\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 HP \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xBD\xD0\xBE", "HP \xD1\x83\xD0\xB6\xD0\xB5 \xD0\xBF\xD0\xBE\xD0\xBB\xD0\xBD\xD0\xBE\xD0\xB5", "\xD0\x9B\xD0\xB5\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xB2 \xD0\xBE\xD1\x87\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB4\xD0\xB8", "\xD0\x9B\xD0\xB5\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 \xD0\xB7\xD0\xB0\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xBA\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE"},
    {"TUR", "Yerel D\xC3\xBCnya HUD", "Konum", "d\xC3\xBCnya bekleniyor", "kullan\xC4\xB1lam\xC4\xB1yor", "sapma", "Can", "Akt\xC3\xB6r", "B\xC3\xB6lge", "Sat\xC4\xB1r", "\xC5\x9F" "ehir", "g\xC3\xBCvenli", "\xC3\xA7" "at\xC4\xB1\xC5\x9Fma", "a\xC3\xA7\xC4\xB1k", "Tam \xC4\xB0yile\xC5\x9Ftir (Yerel)", "Can okunam\xC4\xB1yor", "Can zaten dolu", "Yerel iyile\xC5\x9Ftirme s\xC4\xB1rada", "\xC4\xB0yile\xC5\x9Ftirme engellendi"},
    {"JPN", "\xE3\x83\x8D\xE3\x82\xA4\xE3\x83\x86\xE3\x82\xA3\xE3\x83\x96\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89 HUD", "\xE5\xBA\xA7\xE6\xA8\x99", "\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xE5\xBE\x85\xE6\xA9\x9F\xE4\xB8\xAD", "\xE5\x8F\x96\xE5\xBE\x97\xE4\xB8\x8D\xE5\x8F\xAF", "\xE6\x96\xB9\xE4\xBD\x8D", "HP", "\xE3\x82\xA2\xE3\x82\xAF\xE3\x82\xBF\xE3\x83\xBC", "\xE3\x82\xA8\xE3\x83\xAA\xE3\x82\xA2", "\xE8\xA1\x8C", "\xE8\xA1\x97", "\xE5\xAE\x89\xE5\x85\xA8", "\xE6\x88\xA6\xE9\x97\x98", "\xE3\x83\x95\xE3\x82\xA3\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89", "\xE5\xAE\x8C\xE5\x85\xA8\xE5\x9B\x9E\xE5\xBE\xA9 (Native)", "HP \xE8\xAA\xAD\xE3\x81\xBF\xE5\x8F\x96\xE3\x82\x8A\xE4\xB8\x8D\xE5\x8F\xAF", "HP \xE3\x81\xAF\xE6\xBA\x80\xE3\x82\xBF\xE3\x83\xB3\xE3\x81\xA7\xE3\x81\x99", "\xE3\x83\x8D\xE3\x82\xA4\xE3\x83\x86\xE3\x82\xA3\xE3\x83\x96\xE5\x9B\x9E\xE5\xBE\xA9\xE3\x82\x92\xE8\xA6\x81\xE6\xB1\x82", "\xE5\x9B\x9E\xE5\xBE\xA9\xE3\x81\x8C\xE3\x83\x96\xE3\x83\xAD\xE3\x83\x83\xE3\x82\xAF\xE3\x81\x95\xE3\x82\x8C\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F"},
    {"KOR", "\xEB\x84\xA4\xEC\x9D\xB4\xED\x8B\xB0\xEB\xB8\x8C \xEC\x9B\x94\xEB\x93\x9C HUD", "\xEC\x9C\x84\xEC\xB9\x98", "\xEC\x9B\x94\xEB\x93\x9C \xEB\x8C\x80\xEA\xB8\xB0 \xEC\xA4\x91", "\xEC\x82\xAC\xEC\x9A\xA9 \xEB\xB6\x88\xEA\xB0\x80", "\xEB\xB0\xA9\xED\x96\xA5", "HP", "\xEC\x95\xA1\xED\x84\xB0", "\xEA\xB5\xAC\xEC\x97\xAD", "\xED\x96\x89", "\xEB\xA7\x88\xEC\x9D\x84", "\xEC\x95\x88\xEC\xA0\x84", "\xEC\xA0\x84\xED\x88\xAC", "\xED\x95\x84\xEB\x93\x9C", "\xEC\xA0\x84\xEC\xB2\xB4 \xED\x9A\x8C\xEB\xB3\xB5 (Native)", "HP \xEC\x9D\xBD\xEA\xB8\xB0 \xEB\xB6\x88\xEA\xB0\x80", "HP\xEA\xB0\x80 \xEC\x9D\xB4\xEB\xAF\xB8 \xEA\xB0\x80\xEB\x93\x9D \xEC\xB0\xB8", "\xEB\x84\xA4\xEC\x9D\xB4\xED\x8B\xB0\xEB\xB8\x8C \xED\x9A\x8C\xEB\xB3\xB5 \xEC\x9A\x94\xEC\xB2\xAD", "\xED\x9A\x8C\xEB\xB3\xB5 \xEC\xB0\xA8\xEB\x8B\xA8\xEB\x90\xA8"},
    {"ZHO-CN", "\xE5\x8E\x9F\xE7\x94\x9F\xE4\xB8\x96\xE7\x95\x8C HUD", "\xE5\x9D\x90\xE6\xA0\x87", "\xE7\xAD\x89\xE5\xBE\x85\xE4\xB8\x96\xE7\x95\x8C\xE5\x8A\xA0\xE8\xBD\xBD", "\xE4\xB8\x8D\xE5\x8F\xAF\xE7\x94\xA8", "\xE6\x9C\x9D\xE5\x90\x91", "HP", "\xE5\xAE\x9E\xE4\xBD\x93", "\xE5\x8C\xBA\xE5\x9F\x9F", "\xE8\xA1\x8C", "\xE5\x9F\x8E\xE9\x95\x87", "\xE5\xAE\x89\xE5\x85\xA8", "\xE6\x88\x98\xE6\x96\x97", "\xE9\x87\x8E\xE5\xA4\x96", "\xE5\xAE\x8C\xE5\x85\xA8\xE6\xB2\xBB\xE7\x96\x97 (\xE5\x8E\x9F\xE7\x94\x9F)", "\xE6\x97\xA0\xE6\xB3\x95\xE8\xAF\xBB\xE5\x8F\x96 HP", "HP \xE5\xB7\xB2\xE6\xBB\xA1", "\xE5\xB7\xB2\xE8\xAF\xB7\xE6\xB1\x82\xE5\x8E\x9F\xE7\x94\x9F\xE6\xB2\xBB\xE7\x96\x97", "\xE6\xB2\xBB\xE7\x96\x97\xE8\xA2\xAB\xE6\x8B\xA6\xE6\x88\xAA"},
    {"ZHO-TW", "\xE5\x8E\x9F\xE7\x94\x9F\xE4\xB8\x96\xE7\x95\x8C HUD", "\xE5\xBA\xA7\xE6\xA8\x99", "\xE7\xAD\x89\xE5\xBE\x85\xE4\xB8\x96\xE7\x95\x8C\xE8\xBC\x89\xE5\x85\xA5", "\xE7\x84\xA1\xE6\xB3\x95\xE4\xBD\xBF\xE7\x94\xA8", "\xE6\x9C\x9D\xE5\x90\x91", "HP", "\xE5\xAF\xA6\xE9\xAB\x94", "\xE5\x8D\x80\xE5\x9F\x9F", "\xE5\x88\x97", "\xE5\x9F\x8E\xE9\x8E\xAE", "\xE5\xAE\x89\xE5\x85\xA8", "\xE6\x88\xB0\xE9\xAC\xA5", "\xE9\x87\x8E\xE5\xA4\x96", "\xE5\xAE\x8C\xE5\x85\xA8\xE6\xB2\xBB\xE7\x99\x82 (\xE5\x8E\x9F\xE7\x94\x9F)", "\xE7\x84\xA1\xE6\xB3\x95\xE8\xAE\x80\xE5\x8F\x96 HP", "HP \xE5\xB7\xB2\xE6\xBB\xBF", "\xE5\xB7\xB2\xE8\xAB\x8B\xE6\xB1\x82\xE5\x8E\x9F\xE7\x94\x9F\xE6\xB2\xBB\xE7\x99\x82", "\xE6\xB2\xBB\xE7\x99\x82\xE5\xB7\xB2\xE5\xB0\x81\xE9\x8E\x96"},
    {"ARA", "\xD9\x88\xD8\xA7\xD8\xAC\xD9\x87\xD8\xA9 \xD8\xA7\xD9\x84\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85 HUD", "\xD8\xA7\xD9\x84\xD9\x85\xD9\x88\xD9\x82\xD8\xB9", "\xD8\xA8\xD8\xA7\xD9\x86\xD8\xAA\xD8\xB8\xD8\xA7\xD8\xB1 \xD8\xA7\xD9\x84\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85", "\xD8\xBA\xD9\x8A\xD8\xB1 \xD9\x85\xD8\xAA\xD8\xA7\xD8\xAD", "\xD8\xA7\xD9\x84\xD8\xA7\xD8\xAA\xD8\xAC\xD8\xA7\xD9\x87", "HP", "\xD8\xA7\xD9\x84\xD9\x83\xD8\xA7\xD8\xA6\xD9\x86\xD8\xA7\xD8\xAA", "\xD8\xA7\xD9\x84\xD9\x85\xD9\x86\xD8\xB7\xD9\x82\xD8\xA9", "\xD8\xA7\xD9\x84\xD8\xB5\xD9\x81", "\xD9\x85\xD8\xAF\xD9\x8A\xD9\x86\xD8\xA9", "\xD8\xA2\xD9\x85\xD9\x86\xD8\xA9", "\xD9\x82\xD8\xAA\xD8\xA7\xD9\x84", "\xD9\x85\xD9\x81\xD8\xAA\xD9\x88\xD8\xAD\xD8\xA9", "\xD8\xB4\xD9\x81\xD8\xA7\xD8\xA1 \xD9\x83\xD8\xA7\xD9\x85\xD9\x84", "\xD9\x82\xD8\xB1\xD8\xA7\xD8\xA1\xD8\xA9 HP \xD8\xBA\xD9\x8A\xD8\xB1 \xD9\x85\xD8\xAA\xD8\xA7\xD8\xAD\xD8\xA9", "HP \xD9\x85\xD9\x85\xD8\xAA\xD9\x84\xD8\xA6 \xD8\xA8\xD8\xA7\xD9\x84\xD9\x81\xD8\xB9\xD9\x84", "\xD8\xAA\xD9\x85 \xD8\xB7\xD9\x84\xD8\xA8 \xD8\xA7\xD9\x84\xD8\xB4\xD9\x81\xD8\xA7\xD8\xA1", "\xD8\xAA\xD9\x85 \xD8\xAD\xD8\xB8\xD8\xB1 \xD8\xA7\xD9\x84\xD8\xB4\xD9\x81\xD8\xA7\xD8\xA1"},
};

const Strings* strings_for_code(const char* code) {
    if (code && *code) {
        for (const auto& entry : kStrings) {
            if (std::strcmp(entry.code, code) == 0) return &entry;
        }
    }
    return &kStrings[0];
}

const bsx_interface* g_bsx = nullptr;
const bsx_overlay_ui_service_v1* g_ui = nullptr;
const bsx_world_service_v1* g_world = nullptr;
const bsx_locale_service_v1* g_locale = nullptr;
const Strings* g_strings = &kStrings[0];
uint64_t g_locale_rev = 0;

uint64_t g_panel_id = 0;
uint64_t g_pos_widget = 0;
uint64_t g_hp_widget = 0;
uint64_t g_env_widget = 0;
uint64_t g_heal_widget = 0;
uint64_t g_feedback_widget = 0;
uint64_t g_frame_counter = 0;

void update_status(const char* text) {
    if (g_bsx && g_bsx->set_status && g_bsx->self) {
        g_bsx->set_status(g_bsx->self, text);
    }
}

void resolve_locale_service() {
    if (g_locale || !g_bsx || !g_bsx->get_service) return;
    const auto* loc = static_cast<const bsx_locale_service_v1*>(g_bsx->get_service(BSX_LOCALE_SERVICE_V1));
    if (loc && loc->struct_size >= sizeof(*loc) && loc->api_version >= BSX_LOCALE_VERSION &&
        loc->revision && loc->snapshot) {
        g_locale = loc;
    }
}

// Checks BSX.Locale/1::revision() (~1 ns when unchanged) and updates g_strings on change.
// Returns true when the active language table changed.
bool sync_locale() {
    if (!g_locale) return false;
    const uint64_t rev = g_locale->revision(g_locale->context);
    if (rev == g_locale_rev) return false;
    bsx_locale_snapshot_v1 snap{};
    snap.struct_size = sizeof(snap);
    if (g_locale->snapshot(g_locale->context, &snap) != BSX_OK) return false;
    g_locale_rev = snap.revision;
    const Strings* next = strings_for_code(snap.code);
    if (next == g_strings) return false;
    g_strings = next;
    return true;
}

void format_waiting_lines(char (&pos_buf)[128], char (&hp_buf)[128], char (&env_buf)[128]) {
    std::snprintf(pos_buf, sizeof(pos_buf), "%s: %s", g_strings->pos, g_strings->waiting);
    std::snprintf(hp_buf, sizeof(hp_buf), "%s: -- / --", g_strings->hp);
    std::snprintf(env_buf, sizeof(env_buf), "%s: -- | %s: --", g_strings->actors, g_strings->zone);
}

void refresh_hud() {
    if (!g_ui || !g_panel_id || !g_world) return;

    bsx_world_player_state_v1 ps{};
    ps.struct_size = sizeof(ps);
    char err[256]{};
    const bsx_result rc = g_world->snapshot_player_state(g_world->context, &ps, err, sizeof(err));
    if (rc != BSX_OK) {
        char pos_buf[128]{};
        char hp_buf[128]{};
        char env_buf[128]{};
        format_waiting_lines(pos_buf, hp_buf, env_buf);
        if (err[0]) std::snprintf(pos_buf, sizeof(pos_buf), "%s: %s", g_strings->pos, err);
        g_ui->set_text(g_ui->context, g_panel_id, g_pos_widget, pos_buf);
        g_ui->set_value(g_ui->context, g_panel_id, g_hp_widget, 0, 0.0f, 0);
        g_ui->set_text(g_ui->context, g_panel_id, g_hp_widget, hp_buf);
        g_ui->set_text(g_ui->context, g_panel_id, g_env_widget, env_buf);
        return;
    }

    char pos_buf[128]{};
    if (ps.has_position) {
        std::snprintf(pos_buf, sizeof(pos_buf), "%s: (%.1f, %.1f, %.1f) %s=%.0f",
                      g_strings->pos, ps.position[0], ps.position[1], ps.position[2],
                      g_strings->yaw, ps.has_yaw ? ps.yaw_deg : 0.0);
    } else {
        std::snprintf(pos_buf, sizeof(pos_buf), "%s: %s", g_strings->pos, g_strings->unavailable);
    }
    g_ui->set_text(g_ui->context, g_panel_id, g_pos_widget, pos_buf);

    const char* zone = ps.in_town ? g_strings->zone_town
                     : (ps.in_safe_zone ? g_strings->zone_safe
                     : (ps.in_battle ? g_strings->zone_combat : g_strings->zone_open));
    char env_buf[128]{};
    std::snprintf(env_buf, sizeof(env_buf), "%s: %u | %s: %s | %s: %u",
                  g_strings->actors, ps.actor_total_count,
                  g_strings->zone, zone,
                  g_strings->row, ps.has_character_row ? ps.character_row : 0u);
    g_ui->set_text(g_ui->context, g_panel_id, g_env_widget, env_buf);

    bsx_world_stat_v1 hp{};
    hp.struct_size = sizeof(hp);
    if (g_world->read_stat(g_world->context, 0, 0, &hp, nullptr, 0) != BSX_OK || hp.max <= 0) {
        char hp_buf[128]{};
        std::snprintf(hp_buf, sizeof(hp_buf), "%s: -- / --", g_strings->hp);
        g_ui->set_value(g_ui->context, g_panel_id, g_hp_widget, 0, 0.0f, 0);
        g_ui->set_text(g_ui->context, g_panel_id, g_hp_widget, hp_buf);
    } else {
        const float frac = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(hp.current) / static_cast<float>(hp.max)));
        char hp_buf[128]{};
        std::snprintf(hp_buf, sizeof(hp_buf), "%s: %lld / %lld",
                      g_strings->hp, static_cast<long long>(hp.current), static_cast<long long>(hp.max));
        g_ui->set_value(g_ui->context, g_panel_id, g_hp_widget, 0, frac, 0);
        g_ui->set_text(g_ui->context, g_panel_id, g_hp_widget, hp_buf);
    }
}

void on_ui_action(uint64_t panel_id, uint64_t widget_id, uint32_t kind,
                  uint8_t, float, int32_t, const char*, void*) {
    if (panel_id != g_panel_id || widget_id != g_heal_widget || kind != BSX_OVERLAY_UI_BUTTON) return;
    if (!g_world) return;
    bsx_world_stat_v1 hp{};
    hp.struct_size = sizeof(hp);
    char err[256]{};
    if (g_world->read_stat(g_world->context, 0, 0, &hp, err, sizeof(err)) != BSX_OK || hp.max <= 0) {
        g_ui->set_text(g_ui->context, g_panel_id, g_feedback_widget, err[0] ? err : g_strings->hp_read_err);
        return;
    }
    const int64_t missing = hp.max - hp.current;
    if (missing <= 0) {
        g_ui->set_text(g_ui->context, g_panel_id, g_feedback_widget, g_strings->hp_full);
        return;
    }
    const int64_t delta = (std::min)(int64_t{1000000}, missing);
    if (g_world->queue_stat_add(g_world->context, 0, delta, err, sizeof(err)) == BSX_OK) {
        g_ui->set_text(g_ui->context, g_panel_id, g_feedback_widget, g_strings->heal_queued);
    } else {
        g_ui->set_text(g_ui->context, g_panel_id, g_feedback_widget, err[0] ? err : g_strings->heal_blocked);
    }
}

void rebuild_panel() {
    if (!g_ui) return;
    if (g_panel_id && g_ui->remove_panel) {
        (void)g_ui->remove_panel(g_ui->context, g_panel_id);
        g_panel_id = 0;
        g_pos_widget = 0;
        g_hp_widget = 0;
        g_env_widget = 0;
        g_heal_widget = 0;
        g_feedback_widget = 0;
    }
    if (g_ui->create_panel(g_ui->context, "NativeHUD", g_strings->title, &g_panel_id) == BSX_OK && g_panel_id) {
        char pos_buf[128]{};
        char hp_buf[128]{};
        char env_buf[128]{};
        format_waiting_lines(pos_buf, hp_buf, env_buf);
        (void)g_ui->add_text(g_ui->context, g_panel_id, pos_buf, &g_pos_widget);
        (void)g_ui->add_progress(g_ui->context, g_panel_id, 0.0f, hp_buf, &g_hp_widget);
        (void)g_ui->add_text(g_ui->context, g_panel_id, env_buf, &g_env_widget);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->heal_button, on_ui_action, nullptr, &g_heal_widget);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "", &g_feedback_widget);
    }
}

void ensure_panel_and_services() {
    if (!g_bsx || !g_bsx->get_service) return;
    resolve_locale_service();
    (void)sync_locale();
    if (!g_world) {
        const auto* w = static_cast<const bsx_world_service_v1*>(g_bsx->get_service(BSX_WORLD_SERVICE_V1));
        if (w && w->struct_size >= sizeof(*w) && w->api_version >= 1) g_world = w;
    }
    if (!g_ui) {
        const auto* u = static_cast<const bsx_overlay_ui_service_v1*>(g_bsx->get_service(BSX_OVERLAY_UI_SERVICE_V1));
        if (u && u->struct_size >= sizeof(*u) && u->api_version >= 1) g_ui = u;
    }
    if (g_ui && !g_panel_id) {
        rebuild_panel();
    }
    if (g_ui && g_world) {
        update_status("on: overlay panel + world service");
    } else if (!g_ui && !g_world) {
        update_status("waiting: enable BSX.Overlay; BSX.World/1 needs a newer BSX or BSX.Lua");
    } else if (!g_ui) {
        update_status("waiting: enable [Overlay] Enabled=1 for panel");
    } else {
        update_status("waiting: BSX.World/1 needs a newer BSX or BSX.Lua");
    }
}

void on_plugins_loaded(uint32_t, const void*, void*) {
    ensure_panel_and_services();
}

void on_frame(uint32_t, const void*, void*) {
    ++g_frame_counter;
    resolve_locale_service();
    if (sync_locale() && g_ui && g_panel_id) {
        rebuild_panel();
        refresh_hud();
        return;
    }
    if (g_frame_counter == 1 || g_frame_counter % 30 == 0) {
        refresh_hud();
    }
}

void on_reset(uint32_t, const void*, void*) {
    if (g_ui && g_panel_id) {
        g_ui->set_text(g_ui->context, g_panel_id, g_feedback_widget, "");
        char pos_buf[128]{};
        char hp_buf[128]{};
        char env_buf[128]{};
        format_waiting_lines(pos_buf, hp_buf, env_buf);
        g_ui->set_text(g_ui->context, g_panel_id, g_pos_widget, pos_buf);
        g_ui->set_value(g_ui->context, g_panel_id, g_hp_widget, 0, 0.0f, 0);
        g_ui->set_text(g_ui->context, g_panel_id, g_hp_widget, hp_buf);
        g_ui->set_text(g_ui->context, g_panel_id, g_env_widget, env_buf);
    }
}

const bsx_plugin_info kInfo = {
    sizeof(bsx_plugin_info),
    BSX_API_VERSION,
    "Native World HUD",
    "1.1.0",
    "CDAL",
    nullptr,
    0,
    nullptr,
    nullptr,
    0,
    3,
};
} // namespace

extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) {
    return &kInfo;
}

extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    if (!iface || iface->struct_size < sizeof(*iface) || iface->api_version < 3) return 0;
    g_bsx = iface;
    g_ui = nullptr;
    g_world = nullptr;
    g_locale = nullptr;
    g_strings = &kStrings[0];
    g_locale_rev = 0;
    g_panel_id = 0;
    g_pos_widget = 0;
    g_hp_widget = 0;
    g_env_widget = 0;
    g_heal_widget = 0;
    g_feedback_widget = 0;
    g_frame_counter = 0;
    ensure_panel_and_services();
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_PLUGINS_LOADED, on_plugins_loaded, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_FRAME, on_frame, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_SAVE_LOAD, on_reset, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_TITLE_SCREEN, on_reset, nullptr);
    return 1;
}

extern "C" BSX_EXPORT void bsx_plugin_unload(void) {
    if (g_ui && g_panel_id && g_ui->remove_panel) {
        (void)g_ui->remove_panel(g_ui->context, g_panel_id);
        g_panel_id = 0;
    }
}
