#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <algorithm>
#include <string>
#include <memory>

#include "player/st64_types.h"
#include "player/st64_player.h"
#include "player/st64_audio.h"
#include "ui/st64_screen.h"
#include "ui/st64_filter_win.h"
#include "export/st64_export.h"

using namespace st64;

enum EditMode {
    EDIT_PATTERN = 0,
    EDIT_ORDERLIST,
    EDIT_INSTRUMENT,
    EDIT_TABLES,
    EDIT_NAMES,
    EDIT_SMART,
    EDIT_MODE_COUNT
};

static constexpr int VISIBLE_PATT_ROWS  = 31;
static constexpr int VISIBLE_ORDER_COLS = 14;
static constexpr int VISIBLE_TBL_ROWS   = 15;

struct EditorState {
    EditMode mode = EDIT_PATTERN;
    bool show_smart = false;
    bool show_disk  = false;
    int  disk_pos   = 0;
    bool show_help  = false;
    bool record_mode = true;
    bool follow_play = true;
    int  auto_advance = 1;
    int  step_size = 4;
    bool hex_rows = true;

    // Pattern cursor
    int ep_chn  = 0;
    int ep_col  = 0; // 0=note, 1=instH, 2=instL, 3=cmd, 4=dataH, 5=dataL
    int ep_pos  = 0;
    int ep_view = 0;
    int ep_patt[MAX_CHN] = {0, 1, 2};
    int ep_octave = 3;

    // Orderlist cursor
    int es_chn  = 0;
    int es_pos  = 0;
    int es_view = 0;
    int es_col  = 0;
    int es_mark[MAX_CHN] = {-1, -1, -1}; // Green Space-marked start block per channel for F2!
    std::string current_file;

    // Instrument cursor
    int ei_num  = 2;
    int ei_pos  = 0; // 0..8 fields, 9=name
    int ei_col  = 0; // 0..1 hex nibble

    // Tables cursor
    int et_num  = 0; // 0=WTBL,1=PTBL,2=FTBL,3=STBL
    int et_pos  = 0;
    int et_col  = 0; // 0..3
    int et_view[MAX_TABLES] = {0, 0, 0, 0};

    // Names cursor
    int en_pos  = 0; // 0=name, 1=author, 2=copyright

    // Smart modulator cursor
    int sm_pos  = 0; // 0..19 fields

    // Status message
    char msg[96] = "READY - F1 PLAY, F10 DISK, SHIFT+F10 SMART MODS, F12 HELP";
    int  msg_timer = 300;

    // Pattern clipboard
    PatternRow clip[MAX_PATTROWS + 1];
    int clip_len = 0;

    // Cursor flash
    int flash_cnt = 0;
    int flash_idx = 0;

    void set_msg(const char* text) {
        std::strncpy(msg, text, sizeof(msg) - 1);
        msg[sizeof(msg) - 1] = 0;
        msg_timer = 240;
    }
};

static int hex_val(SDL_Keycode k) {
    if (k >= SDLK_0 && k <= SDLK_9) return k - SDLK_0;
    if (k >= SDLK_a && k <= SDLK_f) return 10 + (k - SDLK_a);
    return -1;
}

// Identical GoatTracker 2 piano keyboard mapping
static int key_to_note(SDL_Keycode k, int octave) {
    int base = FIRSTNOTE + octave * 12;
    switch (k) {
        // Lower octave
        case SDLK_z: return base + 0;
        case SDLK_s: return base + 1;
        case SDLK_x: return base + 2;
        case SDLK_d: return base + 3;
        case SDLK_c: return base + 4;
        case SDLK_v: return base + 5;
        case SDLK_g: return base + 6;
        case SDLK_b: return base + 7;
        case SDLK_h: return base + 8;
        case SDLK_n: return base + 9;
        case SDLK_j: return base + 10;
        case SDLK_m: return base + 11;
        // Upper octave
        case SDLK_q: return base + 12;
        case SDLK_2: return base + 13;
        case SDLK_w: return base + 14;
        case SDLK_3: return base + 15;
        case SDLK_e: return base + 16;
        case SDLK_r: return base + 17;
        case SDLK_5: return base + 18;
        case SDLK_t: return base + 19;
        case SDLK_6: return base + 20;
        case SDLK_y: return base + 21;
        case SDLK_7: return base + 22;
        case SDLK_u: return base + 23;
        case SDLK_i: return base + 24;
        case SDLK_9: return base + 25;
        case SDLK_o: return base + 26;
        case SDLK_0: return base + 27;
        case SDLK_p: return base + 28;
        default: return -1;
    }
}

static void clamp_pattern_view(EditorState& ed) {
    if (ed.ep_pos < 0) ed.ep_pos = 0;
    if (ed.ep_pos > MAX_PATTROWS - 1) ed.ep_pos = MAX_PATTROWS - 1;
    if (ed.ep_pos < ed.ep_view) ed.ep_view = ed.ep_pos;
    if (ed.ep_pos >= ed.ep_view + VISIBLE_PATT_ROWS)
        ed.ep_view = ed.ep_pos - VISIBLE_PATT_ROWS + 1;
    if (ed.ep_view < 0) ed.ep_view = 0;
}

static void clamp_order_view(EditorState& ed) {
    if (ed.es_pos < 0) ed.es_pos = 0;
    if (ed.es_pos > MAX_SONGLEN) ed.es_pos = MAX_SONGLEN;
    if (ed.es_pos < ed.es_view) ed.es_view = ed.es_pos;
    if (ed.es_pos >= ed.es_view + VISIBLE_ORDER_COLS)
        ed.es_view = ed.es_pos - VISIBLE_ORDER_COLS + 1;
    if (ed.es_view < 0) ed.es_view = 0;
}

static void clamp_table_view(EditorState& ed) {
    if (ed.et_pos < 0) ed.et_pos = 0;
    if (ed.et_pos >= MAX_TABLELEN) ed.et_pos = MAX_TABLELEN - 1;
    int& v = ed.et_view[ed.et_num];
    if (ed.et_pos < v) v = ed.et_pos;
    if (ed.et_pos >= v + VISIBLE_TBL_ROWS) v = ed.et_pos - VISIBLE_TBL_ROWS + 1;
    if (v < 0) v = 0;
}

static void adjust_smart_field(SmartInstr& sm, int pos, int delta) {
    auto clamp_u8 = [&](uint8_t& v, int lo, int hi) {
        int nv = std::clamp((int)v + delta, lo, hi);
        v = static_cast<uint8_t>(nv);
    };
    switch (pos) {
        case 0:  clamp_u8(sm.hr_mode, 0, HR_COUNT - 1); break;
        case 1:  clamp_u8(sm.hr_ticks, 0, 2); break;
        case 2:  clamp_u8(sm.hr_ad, 0, 255); break;
        case 3:  clamp_u8(sm.hr_sr, 0, 255); break;
        case 4:  clamp_u8(sm.hr_wave, 0, 255); break;
        case 5:  clamp_u8(sm.gate_len, 0, 255); break;
        case 6:  break; // reserved (WS 1+ removed; global speed uses F11)
        case 7:  clamp_u8(sm.flt_route, 0, 1); break;
        case 8:  clamp_u8(sm.flt_mode, 0, 7); break;
        case 9:  clamp_u8(sm.flt_res, 0, 15); break;
        case 10: clamp_u8(sm.flt_cutoff, 0, 255); break;
        case 11: clamp_u8(sm.flt_curve, 0, FCURVE_COUNT - 1); break;
        case 12: {
            int nv = std::clamp((int)(int8_t)sm.flt_env_amt + delta * 4, -128, 127);
            sm.flt_env_amt = static_cast<uint8_t>((int8_t)nv);
            break;
        }
        case 13: clamp_u8(sm.flt_env_dec, 1, 255); break;
        case 14: clamp_u8(sm.flt_keytrack, 0, 127); break;
        case 15: clamp_u8(sm.arp_preset, 0, ARP_COUNT - 1); break;
        case 16: clamp_u8(sm.arp_speed, 1, 15); break;
        case 17: clamp_u8(sm.arp_swing, 0, 7); break;
        case 18: clamp_u8(sm.arp_scale, 0, SCALE_COUNT - 1); break;
        case 19: clamp_u8(sm.arp_root, 0, 11); break;
        case 20: clamp_u8(sm.arp_hr, 0, 1); break;
        case 21: {
            int nv = std::clamp((int)sm.pw_base + delta * 64, 0x0040, 0x0FC0);
            sm.pw_base = static_cast<uint16_t>(nv);
            break;
        }
        case 22: clamp_u8(sm.pw_lfo_shape, 0, PW_LFO_COUNT - 1); break;
        case 23: clamp_u8(sm.pw_lfo_spd, 1, 127); break;
        case 24: clamp_u8(sm.pw_lfo_dep, 0, 127); break;
        case 25: clamp_u8(sm.pw_keytrack, 0, 127); break;
        case 26: clamp_u8(sm.pw_reset, 0, 1); break;
        default: break;
    }
}

static void draw_smart_panel(Screen& scr, const Song& song, const Player& player, const EditorState& ed, uint8_t cc) {
    const Instrument& ins = song.instr[ed.ei_num];
    const SmartInstr& sm = ins.smart;
    static const char* kRootNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

    scr.draw_box(50, 7, 48, 23, CSMART);
    scr.printf(52, 7, CSMART, " SMART MODS  INSTR %02X %-15s ", ed.ei_num, ins.name);

    auto row_col = [&](int idx) -> uint8_t {
        return (ed.mode == EDIT_SMART && ed.sm_pos == idx) ? CEDIT : CNORMAL;
    };
    auto mark = [&](int idx, int x, int y, int w) {
        if (ed.mode == EDIT_SMART && ed.sm_pos == idx) scr.printbg(x, y, cc, w);
    };

    // Hard Restart + TDT-style Gate-Off Length
    scr.printtext(52, 9, CTITLE, "HARD-RESTART + GATE LENGTH");
    scr.printf(52, 10, row_col(0), "Mode:%-4s", Player::hr_mode_name(sm.hr_mode)); mark(0, 57, 10, 4);
    scr.printf(62, 10, row_col(1), "T:%d", sm.hr_ticks);              mark(1, 64, 10, 1);
    scr.printf(66, 10, row_col(2), "AD:%02X", sm.hr_ad);              mark(2, 69, 10, 2);
    scr.printf(72, 10, row_col(3), "SR:%02X", sm.hr_sr);              mark(3, 75, 10, 2);
    scr.printf(78, 10, row_col(4), "Wv:%02X", sm.hr_wave);            mark(4, 81, 10, 2);
    scr.printf(84, 10, row_col(5), "GL:%3d", sm.gate_len);            mark(5, 87, 10, 3);

    // Smart Filter
    scr.printtext(52, 12, CTITLE, "SMART FILTER (6581/8580)");
    scr.printf(52, 13, row_col(7), "Route: %s", sm.flt_route ? "ON " : "OFF"); mark(7, 59, 13, 3);
    scr.printf(65, 13, row_col(8), "Mode: %-5s", Player::filter_mode_name(sm.flt_mode)); mark(8, 71, 13, 5);
    scr.printf(79, 13, row_col(9), "Res:%01X", sm.flt_res);           mark(9, 83, 13, 1);

    scr.printf(52, 14, row_col(10), "Cut:  %02X", sm.flt_cutoff);     mark(10, 58, 14, 2);
    scr.printf(65, 14, row_col(11), "Crv: %-4s", Player::filter_curve_name(sm.flt_curve)); mark(11, 70, 14, 4);
    scr.printf(79, 14, row_col(12), "Env:%+4d", (int)(int8_t)sm.flt_env_amt); mark(12, 83, 14, 4);

    scr.printf(52, 15, row_col(13), "Dec: %3d", sm.flt_env_dec);      mark(13, 57, 15, 3);
    scr.printf(64, 15, row_col(14), "KeyTrk:%3d", sm.flt_keytrack);   mark(14, 71, 15, 3);
    scr.printf(77, 15, row_col(27), "PerIns:%-3s", player.filter_per_instr() ? "YES" : "NO"); mark(27, 84, 15, 3);

    // Smart Arp
    scr.printtext(52, 17, CTITLE, "SMART ARP (CHORD + SCALE LOCK)");
    scr.printf(52, 18, row_col(15), "Chord:%-4s", Player::arp_preset_name(sm.arp_preset)); mark(15, 58, 18, 4);
    scr.printf(65, 18, row_col(16), "Spd:%2d", sm.arp_speed);         mark(16, 69, 18, 2);
    scr.printf(75, 18, row_col(17), "Swing:%d", sm.arp_swing);        mark(17, 81, 18, 1);

    scr.printf(52, 19, row_col(18), "Scale:%-6s", Player::scale_name(sm.arp_scale)); mark(18, 58, 19, 6);
    scr.printf(65, 19, row_col(19), "Root:%-2s", kRootNames[sm.arp_root % 12]); mark(19, 70, 19, 2);
    scr.printf(75, 19, row_col(20), "StepHR:%s", sm.arp_hr ? "ON " : "OFF"); mark(20, 82, 19, 3);

    // Smart Pulse
    scr.printtext(52, 21, CTITLE, "SMART PULSE (PWM LFO + TRACKING)");
    scr.printf(52, 22, row_col(21), "Base:%03X", sm.pw_base);         mark(21, 57, 22, 3);
    scr.printf(65, 22, row_col(22), "LFO:%-4s", Player::pw_lfo_name(sm.pw_lfo_shape)); mark(22, 69, 22, 4);
    scr.printf(76, 22, row_col(23), "Spd:%3d", sm.pw_lfo_spd);        mark(23, 80, 22, 3);

    scr.printf(52, 23, row_col(24), "Dep: %3d", sm.pw_lfo_dep);       mark(24, 57, 23, 3);
    scr.printf(65, 23, row_col(25), "KeyTrk:%3d", sm.pw_keytrack);    mark(25, 72, 23, 3);
    scr.printf(78, 23, row_col(26), "Reset:%s", sm.pw_reset ? "ON " : "OFF"); mark(26, 84, 23, 3);

    scr.printtext(52, 26, CCOMMAND, "UP/DN: SELECT  LEFT/RIGHT: ADJUST  SHIFT: FAST");
    scr.printtext(52, 27, CCOMMAND, "SHIFT+F10: BACK TO CLASSIC GT2 TABLES");
    scr.printtext(52, 28, CSMART,   "ENGINE: RESID CYCLE-ACCURATE (6581/8580)");
}

static void draw_disk_overlay(Screen& scr, const EditorState& ed, uint8_t cc) {
    // Fully clear interior so nothing from the screen behind bleeds through!
    for (int row = 8; row <= 23; ++row) {
        scr.printblankc(22, row, 0x00, 56);
    }
    scr.draw_box(22, 8, 56, 16, CTITLE);
    scr.printtext(39, 8, CSMART, " DISK & EXPORT MENU ");
    const char* items[5] = {
        "LOAD SONG...     (.sht / GT2 .sng)",
        "SAVE SONG AS...  (Windows Explorer)",
        "EXPORT ASM...    (6502 source)",
        "EXPORT SID...    (PSID v2)",
        "EXPORT PRG...    (C64 executable)"
    };
    for (int i = 0; i < 5; ++i) {
        uint8_t col = (ed.disk_pos == i) ? CEDIT : CNORMAL;
        scr.printf(26, 11 + i * 2, col, "  %-48s", items[i]);
        if (ed.disk_pos == i) {
            scr.printbg(26, 11 + i * 2, cc, 50);
            scr.printtext(26, 11 + i * 2, 0x0F | (cc << 4), ">");
        }
    }
    scr.printtext(29, 22, CCOMMAND, "UP/DN: SELECT  ENTER: RUN  ESC/F10: CLOSE");
}

static void draw_help_overlay(Screen& scr) {
    // Fully clear interior so nothing from the screen behind bleeds through!
    for (int row = 3; row <= 32; ++row) {
        scr.printblankc(12, row, 0x00, 76);
    }
    scr.draw_box(12, 3, 76, 30, CTITLE);
    scr.printtext(30, 3, CSMART, " SHARPTRACKER 64 - KEY REFERENCE ");
    int y = 5;
    auto line = [&](const char* k, const char* d) {
        scr.printf(15, y, CSMART, "%-18s", k);
        scr.printtext(34, y, CNORMAL, d);
        y++;
    };
    line("F1 / F2 / F3",   "Play song / from order pos / loop current pattern");
    line("F4 / Shift+F4",  "Stop playback / Mute current channel");
    line("F5 / F6 / F7",   "Pattern / Orderlist / Instrument editor");
    line("F8 / F9",        "Tables (WTBL/PTBL/FTBL/STBL) / Song info");
    line("F10",            "Disk Menu (Load / Save / Export ASM, SID, PRG)");
    line("Shift+F10",      "Toggle SMART MODS panel (HR/Filter/Arp/Pulse)");
    line("F11",            "Cycle Multispeed (1x / 2x / 4x / 8x)");
    line("F12 / ESC",      "Toggle this Help screen");
    line("TAB / Shift+TAB","Switch active editor panel");
    line("SPACE",          "Toggle EDIT / JAM mode");
    line("Alt+1 / 2 / 3",  "Mute / Unmute Channel 1 / 2 / 3");
    line("Alt+S / Alt+P",  "Toggle SID (6581/8580) / Video (PAL/NTSC)");
    line("Alt+F / Alt+Ent","Toggle Follow-Play / Fullscreen");
    line("Z..M / Q..P",    "Piano keys (exact GoatTracker 2 layout)");
    line("A / 1",          "Keyoff (---)    Shift+1: Keyon (+++)");
    line("[ / ] / KP-/+",  "Octave down/up    Instrument prev/next (Numpad)");
    line("INS / DEL / BS", "Insert row / Clear cell / Delete row");
    line("Ctrl+C / Ctrl+V","Copy / Paste current pattern");
    line("Ctrl+S / Ctrl+O","Save / Load song (songs/song.st64)");
    line("Ctrl+E / Ctrl+Q","Export .asm/.sid/.prg  /  Quit");
    y++;
    scr.printtext(15, y++, CTITLE, "PER-INSTRUMENT HARD RESTART MODES (Shift+F10):");
    line("  OFF",          "Legato / no reset (smooth pads & slides)");
    line("  TEST",         "$08 test-bit zero-phase reset + AD/SR drain");
    line("  41HR",         "Classic $41 pulse HR (bypasses ADSR delay bug)");
    line("  TAKI",         "Natural Beat/Taki double-snap: $08 -> $41 spike");
    scr.printtext(28, 31, CPLAYING, "PRESS F12 OR ESC TO CLOSE HELP");
}

static void draw_ui(Screen& scr, Song& song, Player& player, const AudioEngine& audio, EditorState& ed) {
    static const uint8_t kCursorBg[4] = {1, 9, 11, 9};
    uint8_t cc = kCursorBg[ed.flash_idx & 3];

    scr.clear(0x00);

    // Follow-play tracking (1:1 GT2 behavior)
    if (ed.follow_play && player.is_playing()) {
        for (int c = 0; c < MAX_CHN; ++c) {
            const ChannelState& ch = player.channel(c);
            ed.ep_patt[c] = ch.patt_num;
            if (c == ed.ep_chn) {
                int r = std::clamp((int)ch.patt_ptr - 1, 0, song.patt_len[ed.ep_patt[c]]);
                ed.ep_pos = r;
                ed.ep_view = ed.ep_pos - VISIBLE_PATT_ROWS / 2;
                if (ed.ep_view < 0) ed.ep_view = 0;
            }
        }
    }

    // -------------------------------------------------------------------------
    // Row 0: Exact GT2 top status bar (white on blue)
    // -------------------------------------------------------------------------
    scr.printblankc(0, 0, CSTATUS, SCR_COLS);
    scr.printf(0, 0, CSTATUS, "SharpTracker 64 - %s", song.name);

    int mult = song.multiplier ? song.multiplier : 1;
    scr.printtext(50, 0, CSTATUS, "reSID");
    scr.printtext(57, 0, 0x1E, song.ntsc ? "NTSC" : " PAL");
    scr.printtext(62, 0, 0x1E, song.sid_model ? "8580" : "6581");
    scr.printf(67, 0, CSTATUS, "HR:%04X", song.adparam);
    scr.printf(75, 0, 0x1A, "%dx", mult);
    scr.printf(78, 0, 0x1F, "F10=DSK");
    scr.printf(86, 0, 0x1E, "SF10=SM");
    scr.printf(94, 0, 0x1F, "F12=H");

    // -------------------------------------------------------------------------
    // Left side: 3-channel Pattern Editor (1:1 GT2 columns: 2, 17, 32)
    // -------------------------------------------------------------------------
    for (int c = 0; c < MAX_CHN; ++c) {
        int px = 2 + c * 15;
        int pnum = ed.ep_patt[c];
        const ChannelState& ch = player.channel(c);
        scr.printf(px, 2, ch.mute ? CMUTE : CTITLE, "CHN %d PATT.%02X", c + 1, pnum);

        for (int d = 0; d < VISIBLE_PATT_ROWS; ++d) {
            int r = ed.ep_view + d;
            int y = 3 + d;
            if (r < 0 || r > song.patt_len[pnum]) continue;

            uint8_t col = CNORMAL;
            if (player.is_playing() && ch.patt_num == pnum && ((int)ch.patt_ptr - 1) == r)
                col = CPLAYING;
            if (ch.mute) col = CMUTE;
            if (r == ed.ep_pos) col = CEDIT;

            uint8_t rcol = (r % ed.step_size == 0) ? CCOMMAND : CNORMAL;
            if (ed.hex_rows) scr.printf(px, y, rcol, " %02X", r);
            else             scr.printf(px, y, rcol, " %02d", r);

            const PatternRow& row = song.patt[pnum][r];
            if (row.note == ENDPATT) {
                scr.printtext(px + 4, y, (col == CNORMAL) ? CCOMMAND : col, "PATT. END");
            } else {
                uint8_t ncol = (col == CNORMAL) ? CCOMMAND : col;
                scr.printtext(px + 4, y, ncol, Player::note_name(row.note));
                if (row.inst) scr.printf(px + 8, y, col, "%02X", row.inst);
                else          scr.printtext(px + 8, y, col, "..");
                if (row.cmd || row.data) {
                    scr.printf(px + 10, y, ncol, "%1X", row.cmd & 0x0F);
                    scr.printf(px + 11, y, col,  "%02X", row.data);
                } else {
                    scr.printtext(px + 10, y, col, "...");
                }
            }

            // Active pattern cursor
            if (ed.mode == EDIT_PATTERN && ed.ep_chn == c && r == ed.ep_pos) {
                if (ed.ep_col == 0) scr.printbg(px + 4, y, cc, 3);
                else                scr.printbg(px + 7 + ed.ep_col, y, cc, 1);
            }
        }
    }

    // -------------------------------------------------------------------------
    // Right top: Orderlist (1:1 GT2 row 2..5, col 50)
    // -------------------------------------------------------------------------
    scr.printf(50, 2, CTITLE, "CHN ORDERLIST (SUBTUNE 00, POS %02X)", ed.es_pos);
    for (int c = 0; c < MAX_CHN; ++c) {
        scr.printf(50, 3 + c, C_WHITE, " %d ", c + 1);
        for (int d = 0; d < VISIBLE_ORDER_COLS; ++d) {
            int p = ed.es_view + d;
            if (p < 0 || p > song.order_len[0][c] + 1 || p > MAX_SONGLEN) continue;
            uint8_t e = song.order[0][c][p];
            uint8_t col = CNORMAL;
            if (player.is_playing() && (player.channel(c).song_ptr - 1) == p) col = CPLAYING;
            if (ed.es_mark[c] == p) col = CPLAYING;
            if (p == ed.es_pos && c == ed.es_chn) col = CEDIT;
            if (e == LOOPSONG)      scr.printtext(54 + d * 3, 3 + c, CCOMMAND, "RST");
            else if (e >= TRANSUP)  scr.printf(54 + d * 3, 3 + c, CCOMMAND, "+%1X ", e & 0x0F);
            else if (e >= TRANSDOWN)scr.printf(54 + d * 3, 3 + c, CCOMMAND, "-%1X ", 16 - (e & 0x0F));
            else if (e >= REPEAT)   scr.printf(54 + d * 3, 3 + c, CCOMMAND, "R%1X ", (e + 1) & 0x0F);
            else                    scr.printf(54 + d * 3, 3 + c, col, "%02X ", e);

            // Highlight Space-marked start block in green (exact GT2 feel!)
            if (ed.es_mark[c] == p) {
                scr.printbg(54 + d * 3, 3 + c, 2, 2);
            }
            if (ed.mode == EDIT_ORDERLIST && ed.es_chn == c && ed.es_pos == p) {
                scr.printbg(54 + d * 3 + ed.es_col, 3 + c, cc, 1);
            }
        }
    }

    // -------------------------------------------------------------------------
    // Right middle: Either Smart Modulator Panel (F10) OR classic GT2 Instr + Tables
    // -------------------------------------------------------------------------
    if (ed.show_smart) {
        draw_smart_panel(scr, song, player, ed, cc);
    } else {
        const Instrument& ins = song.instr[ed.ei_num];
        scr.printf(50, 7, CTITLE, "INSTRUMENT NUM. %02X  %-16s", ed.ei_num, ins.name);

        auto icol = [&](int idx) { return (ed.ei_pos == idx) ? CEDIT : CNORMAL; };
        scr.printf(50, 8,  icol(0), "Attack/Decay    %02X", ins.ad);
        scr.printf(50, 9,  icol(1), "Sustain/Release %02X", ins.sr);
        scr.printf(50, 10, icol(2), "Wavetable Pos   %02X", ins.ptr[WTBL]);
        scr.printf(50, 11, icol(3), "Pulsetable Pos  %02X", ins.ptr[PTBL]);
        scr.printf(50, 12, icol(4), "Filtertable Pos %02X", ins.ptr[FTBL]);

        scr.printf(70, 8,  icol(5), "Vibrato Param   %02X", ins.ptr[STBL]);
        scr.printf(70, 9,  icol(6), "Vibrato Delay   %02X", ins.vibdelay);
        scr.printf(70, 10, icol(7), "HR/Gate Timer   %02X", ins.gatetimer);
        scr.printf(70, 11, icol(8), "1stFrame Wave   %02X", ins.firstwave);
        scr.printf(70, 12, icol(9), "Gate Off Length %02X", ins.smart.gate_len & 0x0F);
        scr.printf(70, 13, CSMART,  "Smart: F:%d A:%d P:%d",
            ins.smart.flt_route,
            ins.smart.arp_preset != ARP_OFF ? 1 : 0,
            ins.smart.pw_lfo_shape != PW_LFO_OFF ? 1 : 0);

        if (ed.mode == EDIT_INSTRUMENT) {
            if (ed.ei_pos < 10) {
                scr.printbg(66 + ed.ei_col + 20 * (ed.ei_pos / 5), 8 + (ed.ei_pos % 5), cc, 1);
            } else {
                scr.printbg(70 + (int)std::strlen(ins.name), 7, cc, 1);
            }
        }

        // Tables (WTBL / PTBL / FTBL / STBL)
        scr.printtext(50, 14, CTITLE, "WAVE TBL  PULSETBL  FILT.TBL  SPEEDTBL");
        for (int t = 0; t < MAX_TABLES; ++t) {
            for (int d = 0; d < VISIBLE_TBL_ROWS; ++d) {
                int p = ed.et_view[t] + d;
                if (p < 0 || p >= MAX_TABLELEN) continue;
                uint8_t lt = song.ltable[t][p];
                uint8_t rt = song.rtable[t][p];
                uint8_t col = CNORMAL;
                if (t == WTBL && lt >= WAVECMD) col = CCOMMAND;
                if (t == PTBL && lt >= 0x80)    col = CCOMMAND;
                if (t == FTBL && (lt >= 0x80 || (lt == 0 && rt != 0))) col = CCOMMAND;
                if (p == ed.et_pos && t == ed.et_num) col = CEDIT;
                scr.printf(50 + t * 10, 15 + d, col, "%02X:%02X %02X", p + 1, lt, rt);
            }
        }
        if (ed.mode == EDIT_TABLES) {
            int cx = 53 + ed.et_num * 10 + (ed.et_col & 1) + (ed.et_col / 2) * 3;
            int cy = 15 + ed.et_pos - ed.et_view[ed.et_num];
            scr.printbg(cx, cy, cc, 1);
        }
    }

    // -------------------------------------------------------------------------
    // Song Info (1:1 GT2 rows 31..33, col 50)
    // -------------------------------------------------------------------------
    scr.printtext(50, 31, CTITLE, "NAME   ");
    scr.printf(57, 31, (ed.mode == EDIT_NAMES && ed.en_pos == 0) ? CEDIT : CNORMAL, "%-32s", song.name);
    scr.printtext(50, 32, CTITLE, "AUTHOR ");
    scr.printf(57, 32, (ed.mode == EDIT_NAMES && ed.en_pos == 1) ? CEDIT : CNORMAL, "%-32s", song.author);
    scr.printtext(50, 33, CTITLE, "COPYR. ");
    scr.printf(57, 33, (ed.mode == EDIT_NAMES && ed.en_pos == 2) ? CEDIT : CNORMAL, "%-32s", song.copyright);

    // -------------------------------------------------------------------------
    // Bottom status bar (rows 35..36) + Live 6502 Rasterline Performance Meter
    // -------------------------------------------------------------------------
    scr.printf(0, 35, CTITLE, "OCTAVE %d", ed.ep_octave);
    scr.printtext(0, 36, ed.record_mode ? CPLAYING : CSMART, ed.record_mode ? "EDITMODE" : "JAM MODE");
    scr.printtext(10, 35, player.is_playing() ? CPLAYING : CALERT, player.is_playing() ? "PLAYING" : "STOPPED");

    const PerfStats& pf = player.perf();
    uint8_t rl_col = (pf.rasterlines > 180) ? CALERT : ((pf.rasterlines > 90) ? CSMART : CPLAYING);
    scr.printf(19, 35, rl_col, "RL:%02d/312 PK:%02d CYC:%4d WR:%02d",
        pf.rasterlines, pf.peak_rasterlines, pf.cycles_per_frame, pf.sid_writes);
    scr.printf(19, 36, CNORMAL, "%s", ed.msg);

    scr.printtext(79, 35, CTITLE, " CHN1   CHN2   CHN3 ");
    for (int c = 0; c < MAX_CHN; ++c) {
        const ChannelState& ch = player.channel(c);
        int sp = std::max(0, (int)ch.song_ptr - 1);
        int rp = std::max(0, (int)ch.patt_ptr - 1);
        scr.printf(79 + c * 7, 36, ch.mute ? CMUTE : CEDIT, "%03d/%02d", sp, rp);
    }

    if (ed.show_disk) {
        draw_disk_overlay(scr, ed, cc);
    }

    if (ed.show_help) {
        draw_help_overlay(scr);
    }

    // Mini oscilloscope tucked cleanly in bottom-right of status row 30..31?
    // Draw live waveform in the right margin above Song Info (pixels x=720..792, y=240..464 area)
    scr.present();
    (void)audio;
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    auto song_ptr = std::make_unique<Song>();
    Song& song = *song_ptr;
    bool loaded_default = Exporter::load_song(song, "songs/song2.sht");
    if (!loaded_default) {
        Player::load_demo_song(song);
    }

    auto player_ptr = std::make_unique<Player>();
    Player& player = *player_ptr;
    player.set_song(&song);

    auto audio_ptr = std::make_unique<AudioEngine>();
    AudioEngine& audio = *audio_ptr;
    if (!audio.init(&player, 44100)) {
        std::fprintf(stderr, "Warning: Audio init failed: %s\n", SDL_GetError());
    } else {
        audio.set_sid_model(song.sid_model);
        audio.set_ntsc(song.ntsc != 0);
        audio.set_multiplier(song.multiplier ? song.multiplier : 1);
    }

    auto scr_ptr = std::make_unique<Screen>();
    Screen& scr = *scr_ptr;
    if (!scr.init("SharpTracker 64 (reSID Engine - GT2 1:1 Layout)", 2)) {
        std::fprintf(stderr, "Screen init failed: %s\n", SDL_GetError());
        audio.shutdown();
        SDL_Quit();
        return 1;
    }

    auto ed_ptr = std::make_unique<EditorState>();
    EditorState& ed = *ed_ptr;
    if (loaded_default) {
        ed.current_file = "songs\\song2.sht";
        ed.ep_patt[0] = song.order[0][0][0];
        ed.ep_patt[1] = song.order[0][1][0];
        ed.ep_patt[2] = song.order[0][2][0];
        ed.set_msg("LOADED songs\\song2.sht");
    }
    auto flt_win = std::make_unique<FilterWindow>();
    bool running = true;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
                break;
            }
            if (flt_win->is_open()) {
                flt_win->handle_event(ev, song, player);
                // Do not let clicks inside the Filter Window also trigger main-window hit-testing!
                if ((ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP || ev.type == SDL_MOUSEMOTION)
                    && ev.button.windowID == flt_win->window_id()) {
                    continue;
                }
            }
            if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int cx = 0, cy = 0;
                if (scr.window_to_cell(ev.button.x, ev.button.y, cx, cy)) {
                    // Clicking header or any row under FILT.TBL (cols 68..80, rows 14..29) opens the Virtual Filter Window!
                    if (!ed.show_smart && cx >= 68 && cx <= 80 && cy >= 14 && cy < 15 + VISIBLE_TBL_ROWS) {
                        int ftbl_row = (cy == 14) ? ed.et_view[FTBL] : (ed.et_view[FTBL] + (cy - 15));
                        flt_win->open(ftbl_row);
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "VIRTUAL FILTER VIEW - FTBL %02X", ftbl_row + 1);
                        ed.set_msg(buf);
                    } else {
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "CLICK COL=%d ROW=%d (FILT=70..78,14..29)", cx, cy);
                        ed.set_msg(buf);
                    }
                }
            }
            if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode k = ev.key.keysym.sym;
                SDL_Keymod mod = static_cast<SDL_Keymod>(ev.key.keysym.mod);
                bool ctrl  = (mod & KMOD_CTRL) != 0;
                bool shift = (mod & KMOD_SHIFT) != 0;
                bool alt   = (mod & KMOD_ALT) != 0;

                // Global hotkeys
                if (k == SDLK_q && ctrl) { running = false; break; }
                if (k == SDLK_f && ctrl) {
                    if (flt_win->is_open()) flt_win->close();
                    else flt_win->open(ed.et_num == FTBL ? ed.et_pos : 0);
                    continue;
                }
                if (k == SDLK_RETURN && alt) { scr.toggle_fullscreen(); continue; }
                if (k == SDLK_ESCAPE && ed.show_smart) {
                    ed.show_smart = false;
                    ed.mode = EDIT_INSTRUMENT;
                    ed.set_msg("CLASSIC GT2 VIEW");
                    continue;
                }
                if (k == SDLK_F12 || (k == SDLK_ESCAPE && ed.show_help)) {
                    ed.show_help = !ed.show_help;
                    continue;
                }
                if (ed.show_help) continue;

                // Disk Menu handling (F10 without Shift, exact GT2 convention)
                if (ed.show_disk) {
                    if (k == SDLK_ESCAPE || (k == SDLK_F10 && !shift)) {
                        ed.show_disk = false;
                        continue;
                    }
                    if (k == SDLK_UP)   { ed.disk_pos = (ed.disk_pos + 4) % 5; continue; }
                    if (k == SDLK_DOWN) { ed.disk_pos = (ed.disk_pos + 1) % 5; continue; }
                    if (k == SDLK_RETURN) {
                        auto load_path = [&](const char* path, const char* ok_msg) {
                            bool ok = false;
                            int new_sid = 1, new_mult = 1;
                            bool new_ntsc = false;
                            {
                                std::lock_guard<std::mutex> lk(audio.mutex());
                                player.stop();
                                ok = Exporter::load_song(song, path);
                                if (ok) {
                                    std::string low = path;
                                    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                                    bool is_gt2 = (low.size() >= 4 && low.compare(low.size() - 4, 4, ".sng") == 0);
                                    player.set_filter_per_instr(!is_gt2);
                                    player.set_gt2_mode(is_gt2);
                                    new_sid = song.sid_model;
                                    new_ntsc = (song.ntsc != 0);
                                    new_mult = song.multiplier ? song.multiplier : 1;
                                    ed.ep_patt[0] = song.order[0][0][0];
                                    ed.ep_patt[1] = song.order[0][1][0];
                                    ed.ep_patt[2] = song.order[0][2][0];
                                    ed.ep_pos = 0; ed.ep_view = 0;
                                    ed.es_pos = 0; ed.es_view = 0;
                                }
                            }
                            if (ok) {
                                // Call audio setters OUTSIDE mutex scope (they lock internally!)
                                audio.set_sid_model(new_sid);
                                audio.set_ntsc(new_ntsc);
                                audio.set_multiplier(new_mult);
                                ed.set_msg(ok_msg);
                            } else {
                                ed.set_msg("FILE NOT FOUND");
                            }
                        };
                        if (ed.disk_pos == 0) {
                            std::string p = Exporter::dialog_open_sht();
                            if (!p.empty()) {
                                ed.current_file = p;
                                load_path(p.c_str(), "SONG LOADED");
                            }
                        } else if (ed.disk_pos == 1) {
                            std::string p = Exporter::dialog_save_sht(ed.current_file.empty() ? "song.sht" : ed.current_file);
                            if (!p.empty()) {
                                std::lock_guard<std::mutex> lk(audio.mutex());
                                if (Exporter::save_song(song, p)) {
                                    ed.current_file = p;
                                    ed.set_msg("SONG SAVED");
                                } else ed.set_msg("SAVE ERROR");
                            }
                        } else if (ed.disk_pos == 2) {
                            std::string p = Exporter::dialog_save_file("Export 6502 ASM", "Assembly (*.asm)\0*.asm\0All Files (*.*)\0*.*\0", "asm", "song.asm");
                            if (!p.empty()) ed.set_msg(Exporter::export_asm(song, p) ? "EXPORTED ASM" : "EXPORT ASM ERROR");
                        } else if (ed.disk_pos == 3) {
                            std::string p = Exporter::dialog_save_file("Export PSID v2", "SID File (*.sid)\0*.sid\0All Files (*.*)\0*.*\0", "sid", "song.sid");
                            if (!p.empty()) ed.set_msg(Exporter::export_sid(song, p) ? "EXPORTED SID" : "EXPORT SID ERROR");
                        } else if (ed.disk_pos == 4) {
                            std::string p = Exporter::dialog_save_file("Export C64 PRG", "C64 PRG (*.prg)\0*.prg\0All Files (*.*)\0*.*\0", "prg", "song.prg");
                            if (!p.empty()) ed.set_msg(Exporter::export_prg(song, p) ? "EXPORTED PRG" : "EXPORT PRG ERROR");
                        }
                        ed.show_disk = false;
                        continue;
                    }
                    continue;
                }

                // Save / Load / Export (native Windows Explorer dialogs!)
                if (ctrl && k == SDLK_s) {
                    std::string p = (shift || ed.current_file.empty())
                        ? Exporter::dialog_save_sht(ed.current_file.empty() ? "song.sht" : ed.current_file)
                        : ed.current_file;
                    if (!p.empty()) {
                        std::lock_guard<std::mutex> lk(audio.mutex());
                        if (Exporter::save_song(song, p)) {
                            ed.current_file = p;
                            ed.set_msg("SONG SAVED");
                        } else ed.set_msg("SAVE ERROR");
                    }
                    continue;
                }
                if (ctrl && k == SDLK_o) {
                    std::string p = Exporter::dialog_open_sht();
                    if (!p.empty()) {
                        bool ok = false;
                        int new_sid = 1, new_mult = 1;
                        bool new_ntsc = false;
                        {
                            std::lock_guard<std::mutex> lk(audio.mutex());
                            player.stop();
                            ok = Exporter::load_song(song, p);
                            if (ok) {
                                std::string low = p;
                                for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                                bool is_gt2 = (low.size() >= 4 && low.compare(low.size() - 4, 4, ".sng") == 0);
                                player.set_filter_per_instr(!is_gt2);
                                player.set_gt2_mode(is_gt2);
                                new_sid = song.sid_model;
                                new_ntsc = (song.ntsc != 0);
                                new_mult = song.multiplier ? song.multiplier : 1;
                                ed.ep_patt[0] = song.order[0][0][0];
                                ed.ep_patt[1] = song.order[0][1][0];
                                ed.ep_patt[2] = song.order[0][2][0];
                                ed.ep_pos = 0; ed.ep_view = 0;
                                ed.es_pos = 0; ed.es_view = 0;
                                ed.es_mark[0] = ed.es_mark[1] = ed.es_mark[2] = -1;
                                ed.current_file = p;
                            }
                        }
                        if (ok) {
                            audio.set_sid_model(new_sid);
                            audio.set_ntsc(new_ntsc);
                            audio.set_multiplier(new_mult);
                            ed.set_msg("SONG LOADED");
                        } else ed.set_msg("FAILED TO LOAD SONG");
                    }
                    continue;
                }
                if (ctrl && k == SDLK_e) {
                    bool ok1 = Exporter::export_asm(song, "exports/song.asm");
                    bool ok2 = Exporter::export_sid(song, "exports/song.sid");
                    bool ok3 = Exporter::export_prg(song, "exports/song.prg");
                    if (ok1 && ok2 && ok3)
                        ed.set_msg("EXPORTED exports/song.{asm,sid,prg}");
                    else
                        ed.set_msg("EXPORT ERROR - CHECK exports/ DIR");
                    continue;
                }

                // Transport (exact GT2 F1-F4)
                if (k == SDLK_F1) {
                    std::lock_guard<std::mutex> lk(audio.mutex());
                    player.reset_peak_perf();
                    player.play_song(0, 0);
                    ed.set_msg("PLAYING SONG (FROM START)");
                    continue;
                }
                if (k == SDLK_F2) {
                    std::lock_guard<std::mutex> lk(audio.mutex());
                    player.reset_peak_perf();
                    // Play from green Space-marked order position if set (exact GT2!)
                    int start_pos = (ed.es_mark[ed.es_chn] >= 0) ? ed.es_mark[ed.es_chn] : ed.es_pos;
                    player.play_song(0, start_pos);
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "PLAYING FROM ORDER POS %02X", start_pos);
                    ed.set_msg(buf);
                    continue;
                }
                if (k == SDLK_F3) {
                    std::lock_guard<std::mutex> lk(audio.mutex());
                    player.reset_peak_perf();
                    player.play_pattern(ed.ep_patt[ed.ep_chn]);
                    ed.set_msg("LOOPING CURRENT PATTERN");
                    continue;
                }
                if (k == SDLK_F4 && shift) {
                    int ch = (ed.mode == EDIT_ORDERLIST) ? ed.es_chn : ed.ep_chn;
                    player.toggle_mute(ch);
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "CHANNEL %d %s", ch + 1, player.is_muted(ch) ? "MUTED" : "UNMUTED");
                    ed.set_msg(buf);
                    continue;
                }
                if (k == SDLK_F4) {
                    std::lock_guard<std::mutex> lk(audio.mutex());
                    player.stop();
                    ed.set_msg("STOPPED");
                    continue;
                }

                // Panel shortcuts (exact GT2 F5-F9 + F10 Smart + F11 Speed)
                if (k == SDLK_F5) { ed.mode = EDIT_PATTERN; continue; }
                if (k == SDLK_F6) { ed.mode = EDIT_ORDERLIST; continue; }
                if (k == SDLK_F7) { ed.show_smart = false; ed.mode = EDIT_INSTRUMENT; continue; }
                if (k == SDLK_F8) { ed.show_smart = false; ed.mode = EDIT_TABLES; continue; }
                if (k == SDLK_F9) { ed.mode = EDIT_NAMES; continue; }
                if (k == SDLK_F10 && !shift) {
                    ed.show_disk = !ed.show_disk;
                    ed.set_msg(ed.show_disk ? "DISK & EXPORT MENU" : "READY");
                    continue;
                }
                if (k == SDLK_F10 && shift) {
                    ed.show_smart = !ed.show_smart;
                    ed.mode = ed.show_smart ? EDIT_SMART : EDIT_INSTRUMENT;
                    ed.set_msg(ed.show_smart ? "SMART MODULATORS ACTIVE" : "CLASSIC GT2 VIEW");
                    continue;
                }
                if (k == SDLK_F11) {
                    int m = song.multiplier;
                    if (m == 1) m = 2;
                    else if (m == 2) m = 4;
                    else if (m == 4) m = 8;
                    else m = 1;
                    song.multiplier = static_cast<uint8_t>(m);
                    audio.set_multiplier(m);
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "MULTISPEED: %dx (%d Hz)", m, (song.ntsc ? 60 : 50) * m);
                    ed.set_msg(buf);
                    continue;
                }

                // Channel mute (Alt+1/2/3) & hardware toggles
                if (alt && k == SDLK_1) { player.toggle_mute(0); continue; }
                if (alt && k == SDLK_2) { player.toggle_mute(1); continue; }
                if (alt && k == SDLK_3) { player.toggle_mute(2); continue; }
                if (alt && k == SDLK_s) {
                    song.sid_model ^= 1;
                    audio.set_sid_model(song.sid_model);
                    ed.set_msg(song.sid_model ? "SID: MOS 8580 (reSID)" : "SID: MOS 6581 (reSID)");
                    continue;
                }
                if (alt && k == SDLK_p) {
                    song.ntsc ^= 1;
                    audio.set_ntsc(song.ntsc != 0);
                    ed.set_msg(song.ntsc ? "VIDEO: NTSC (60 Hz)" : "VIDEO: PAL (50 Hz)");
                    continue;
                }
                if (alt && k == SDLK_f) {
                    ed.follow_play = !ed.follow_play;
                    ed.set_msg(ed.follow_play ? "FOLLOW PLAY: ON" : "FOLLOW PLAY: OFF");
                    continue;
                }

                // Octave & Instrument quick keys (exact GT2: Numpad -/+ switches instrument everywhere!)
                if (k == SDLK_LEFTBRACKET)  { ed.ep_octave = std::max(0, ed.ep_octave - 1); continue; }
                if (k == SDLK_RIGHTBRACKET) { ed.ep_octave = std::min(6, ed.ep_octave + 1); continue; }
                if (k == SDLK_KP_MINUS || (shift && k == SDLK_COMMA)) {
                    ed.ei_num = std::max(1, ed.ei_num - 1);
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "INSTR %02X: %s", ed.ei_num, song.instr[ed.ei_num].name);
                    ed.set_msg(buf);
                    continue;
                }
                if (k == SDLK_KP_PLUS || (shift && k == SDLK_PERIOD)) {
                    ed.ei_num = std::min(MAX_INSTR - 1, ed.ei_num + 1);
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "INSTR %02X: %s", ed.ei_num, song.instr[ed.ei_num].name);
                    ed.set_msg(buf);
                    continue;
                }

                // Space toggles Edit / Jam mode (outside Names & Orderlist!)
                if (k == SDLK_SPACE && ed.mode != EDIT_NAMES && ed.mode != EDIT_ORDERLIST) {
                    ed.record_mode = !ed.record_mode;
                    ed.set_msg(ed.record_mode ? "EDIT MODE" : "JAM MODE");
                    continue;
                }

                // TAB cycles panels
                if (k == SDLK_TAB) {
                    int m = static_cast<int>(ed.mode);
                    if (shift) m = (m + EDIT_MODE_COUNT - 1) % EDIT_MODE_COUNT;
                    else       m = (m + 1) % EDIT_MODE_COUNT;
                    if (m == EDIT_SMART && !ed.show_smart) m = shift ? EDIT_NAMES : EDIT_PATTERN;
                    ed.mode = static_cast<EditMode>(m);
                    continue;
                }

                // Mode-specific editing
                if (ed.mode == EDIT_PATTERN) {
                    int pnum = ed.ep_patt[ed.ep_chn];
                    PatternRow& row = song.patt[pnum][ed.ep_pos];

                    if (k == SDLK_UP)       { ed.ep_pos--; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_DOWN)     { ed.ep_pos++; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_PAGEUP)   { ed.ep_pos -= 8; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_PAGEDOWN) { ed.ep_pos += 8; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_HOME)     { ed.ep_pos = 0; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_END)      { ed.ep_pos = song.patt_len[pnum] - 1; clamp_pattern_view(ed); continue; }
                    if (k == SDLK_LEFT) {
                        if (ed.ep_col > 0) ed.ep_col--;
                        else { ed.ep_chn = (ed.ep_chn + 2) % 3; ed.ep_col = 5; }
                        continue;
                    }
                    if (k == SDLK_RIGHT) {
                        if (ed.ep_col < 5) ed.ep_col++;
                        else { ed.ep_chn = (ed.ep_chn + 1) % 3; ed.ep_col = 0; }
                        continue;
                    }

                    if (k == SDLK_RETURN) {
                        // On command/data columns: jump to the referenced table row (1-based)
                        if (ed.ep_col >= 3) {
                            int target_tbl = -1;
                            if (row.cmd == 0x8) target_tbl = WTBL;
                            else if (row.cmd == 0x9) target_tbl = PTBL;
                            else if (row.cmd == 0xA) target_tbl = FTBL;
                            else if (row.cmd == 0xE || row.cmd == 0x1 || row.cmd == 0x2 || row.cmd == 0x4)
                                target_tbl = STBL;
                            if (target_tbl >= 0 && row.data > 0) {
                                ed.show_smart = false;
                                ed.mode = EDIT_TABLES;
                                ed.et_num = target_tbl;
                                ed.et_pos = std::clamp((int)row.data - 1, 0, MAX_TABLELEN - 1);
                                ed.et_col = 0;
                                clamp_table_view(ed);
                                continue;
                            }
                        }
                        // On note column: Enter inserts release/keyoff (---)
                        if (ed.ep_col == 0) {
                            if (ed.record_mode) {
                                row.note = KEYOFF;
                                ed.ep_pos = (ed.ep_pos + ed.auto_advance) % song.patt_len[pnum];
                                clamp_pattern_view(ed);
                            }
                            std::lock_guard<std::mutex> lk(audio.mutex());
                            player.jam_release(ed.ep_chn);
                            continue;
                        }
                        if (ed.ep_col <= 2 && row.inst > 0) {
                            ed.ei_num = std::clamp((int)row.inst, 1, MAX_INSTR - 1);
                            ed.show_smart = false;
                            ed.mode = EDIT_INSTRUMENT;
                            continue;
                        }
                    }

                    // Copy / Paste pattern
                    if (ctrl && k == SDLK_c) {
                        ed.clip_len = song.patt_len[pnum];
                        std::memcpy(ed.clip, song.patt[pnum], sizeof(PatternRow) * (ed.clip_len + 1));
                        ed.set_msg("PATTERN COPIED");
                        continue;
                    }
                    if (ctrl && k == SDLK_v && ed.clip_len > 0) {
                        song.patt_len[pnum] = ed.clip_len;
                        std::memcpy(song.patt[pnum], ed.clip, sizeof(PatternRow) * (ed.clip_len + 1));
                        ed.set_msg("PATTERN PASTED");
                        continue;
                    }

                    if ((k == SDLK_DELETE || (k == SDLK_BACKSPACE && !shift)) && ed.record_mode) {
                        if (ed.ep_col == 0) { row.note = REST; row.inst = 0; }
                        else if (ed.ep_col <= 2) row.inst = 0;
                        else { row.cmd = 0; row.data = 0; }
                        continue;
                    }
                    if (k == SDLK_INSERT && ed.record_mode) {
                        for (int r = song.patt_len[pnum] - 1; r > ed.ep_pos; --r)
                            song.patt[pnum][r] = song.patt[pnum][r - 1];
                        song.patt[pnum][ed.ep_pos] = {REST, 0, 0, 0};
                        continue;
                    }
                    if (k == SDLK_BACKSPACE && shift && ed.record_mode && ed.ep_pos > 0) {
                        ed.ep_pos--;
                        for (int r = ed.ep_pos; r < song.patt_len[pnum] - 1; ++r)
                            song.patt[pnum][r] = song.patt[pnum][r + 1];
                        song.patt[pnum][song.patt_len[pnum] - 1] = {REST, 0, 0, 0};
                        clamp_pattern_view(ed);
                        continue;
                    }

                    if (ed.ep_col == 0) {
                        if (k == SDLK_a || (k == SDLK_1 && !shift)) {
                            if (ed.record_mode) {
                                row.note = KEYOFF;
                                ed.ep_pos = (ed.ep_pos + ed.auto_advance) % song.patt_len[pnum];
                                clamp_pattern_view(ed);
                            }
                            std::lock_guard<std::mutex> lk(audio.mutex());
                            player.jam_release(ed.ep_chn);
                            continue;
                        }
                        if (k == SDLK_1 && shift) {
                            if (ed.record_mode) {
                                row.note = KEYON;
                                ed.ep_pos = (ed.ep_pos + ed.auto_advance) % song.patt_len[pnum];
                                clamp_pattern_view(ed);
                            }
                            continue;
                        }
                        int note = key_to_note(k, ed.ep_octave);
                        if (note >= FIRSTNOTE && note <= LASTNOTE) {
                            if (ed.record_mode) {
                                row.note = static_cast<uint8_t>(note);
                                row.inst = static_cast<uint8_t>(ed.ei_num);
                                ed.ep_pos = (ed.ep_pos + ed.auto_advance) % song.patt_len[pnum];
                                clamp_pattern_view(ed);
                            }
                            std::lock_guard<std::mutex> lk(audio.mutex());
                            player.jam_note(ed.ep_chn, static_cast<uint8_t>(note), static_cast<uint8_t>(ed.ei_num));
                            continue;
                        }
                    } else {
                        int hv = hex_val(k);
                        if (hv >= 0 && ed.record_mode) {
                            if (ed.ep_col == 1) row.inst = static_cast<uint8_t>((row.inst & 0x0F) | (hv << 4));
                            if (ed.ep_col == 2) row.inst = static_cast<uint8_t>((row.inst & 0xF0) | hv);
                            if (ed.ep_col == 3) row.cmd  = static_cast<uint8_t>(hv);
                            if (ed.ep_col == 4) row.data = static_cast<uint8_t>((row.data & 0x0F) | (hv << 4));
                            if (ed.ep_col == 5) row.data = static_cast<uint8_t>((row.data & 0xF0) | hv);
                            // GT2 behavior: advance horizontally within the hex fields instead of jumping rows!
                            if (ed.ep_col < 5) {
                                ed.ep_col++;
                            } else {
                                ed.ep_pos = (ed.ep_pos + ed.auto_advance) % song.patt_len[pnum];
                                clamp_pattern_view(ed);
                            }
                        }
                    }
                } else if (ed.mode == EDIT_ORDERLIST) {
                    if (k == SDLK_UP)   ed.es_chn = (ed.es_chn + 2) % 3;
                    if (k == SDLK_DOWN) ed.es_chn = (ed.es_chn + 1) % 3;
                    if (k == SDLK_LEFT) {
                        if (ed.es_col > 0) ed.es_col--;
                        else if (ed.es_pos > 0) { ed.es_pos--; ed.es_col = 1; clamp_order_view(ed); }
                    }
                    if (k == SDLK_RIGHT) {
                        if (ed.es_col < 1) ed.es_col++;
                        else if (ed.es_pos < song.order_len[0][ed.es_chn]) { ed.es_pos++; ed.es_col = 0; clamp_order_view(ed); }
                    }
                    if (k == SDLK_HOME)     { ed.es_pos = 0; clamp_order_view(ed); }
                    if (k == SDLK_END)      { ed.es_pos = std::max(0, song.order_len[0][ed.es_chn] - 1); clamp_order_view(ed); }
                    if (k == SDLK_PAGEUP)   { ed.es_pos = std::max(0, ed.es_pos - 8); clamp_order_view(ed); }
                    if (k == SDLK_PAGEDOWN) { ed.es_pos = std::min(song.order_len[0][ed.es_chn], ed.es_pos + 8); clamp_order_view(ed); }
                    if (k == SDLK_SPACE) {
                        // Exact GT2: Space marks/unmarks green start position for F2!
                        if (ed.es_mark[ed.es_chn] == ed.es_pos) {
                            ed.es_mark[ed.es_chn] = -1;
                            ed.set_msg("ORDER START MARK CLEARED");
                        } else {
                            ed.es_mark[0] = ed.es_mark[1] = ed.es_mark[2] = ed.es_pos;
                            char buf[48];
                            std::snprintf(buf, sizeof(buf), "F2 START POS MARKED: %02X", ed.es_pos);
                            ed.set_msg(buf);
                        }
                        continue;
                    }
                    if (k == SDLK_RETURN) {
                        uint8_t e = song.order[0][ed.es_chn][ed.es_pos];
                        if (e < REPEAT) {
                            ed.ep_patt[ed.es_chn] = e;
                            ed.ep_chn = ed.es_chn;
                            ed.ep_pos = 0;
                            ed.ep_view = 0;
                            ed.mode = EDIT_PATTERN;
                        }
                    }
                    int hv = hex_val(k);
                    if (hv >= 0) {
                        uint8_t& e = song.order[0][ed.es_chn][ed.es_pos];
                        if (ed.es_col == 0) e = static_cast<uint8_t>((e & 0x0F) | (hv << 4));
                        else                e = static_cast<uint8_t>((e & 0xF0) | hv);
                        if (ed.es_pos >= song.order_len[0][ed.es_chn])
                            song.order_len[0][ed.es_chn] = ed.es_pos + 1;
                    }
                } else if (ed.mode == EDIT_INSTRUMENT) {
                    Instrument& ins = song.instr[ed.ei_num];
                    if (k == SDLK_UP)   ed.ei_pos = (ed.ei_pos + 10) % 11;
                    if (k == SDLK_DOWN) ed.ei_pos = (ed.ei_pos + 1) % 11;
                    if (k == SDLK_LEFT) {
                        if (ed.ei_pos < 10) {
                            if (ed.ei_col > 0) ed.ei_col = 0;
                            else if (ed.ei_pos >= 5) { ed.ei_pos -= 5; ed.ei_col = 1; }
                        }
                    }
                    if (k == SDLK_RIGHT) {
                        if (ed.ei_pos < 10) {
                            if (ed.ei_col == 0) ed.ei_col = 1;
                            else if (ed.ei_pos <= 4) { ed.ei_pos += 5; ed.ei_col = 0; }
                            else if (ed.ei_pos == 9) { ed.ei_pos = 10; }
                        }
                    }
                    if (k == SDLK_RETURN) {
                        // Exact GT2 behavior: Enter on table pointer jumps straight to that table row!
                        int target_tbl = -1;
                        uint8_t ptr = 0;
                        if (ed.ei_pos == 2)      { target_tbl = WTBL; ptr = ins.ptr[WTBL]; }
                        else if (ed.ei_pos == 3) { target_tbl = PTBL; ptr = ins.ptr[PTBL]; }
                        else if (ed.ei_pos == 4) { target_tbl = FTBL; ptr = ins.ptr[FTBL]; }
                        else if (ed.ei_pos == 5) { target_tbl = STBL; ptr = ins.ptr[STBL]; }

                        if (target_tbl >= 0) {
                            ed.show_smart = false;
                            ed.mode = EDIT_TABLES;
                            ed.et_num = target_tbl;
                            ed.et_pos = (ptr > 0) ? std::clamp((int)ptr - 1, 0, MAX_TABLELEN - 1) : 0;
                            ed.et_col = 0;
                            clamp_table_view(ed);
                            continue;
                        }
                        // On other instrument fields, Enter opens Smart Mods panel
                        ed.show_smart = true;
                        ed.mode = EDIT_SMART;
                        ed.set_msg("SMART MODS (SHIFT+F10 TO RETURN)");
                        continue;
                    }
                    if (k == SDLK_PAGEUP)   ed.ei_num = std::max(1, ed.ei_num - 1);
                    if (k == SDLK_PAGEDOWN) ed.ei_num = std::min(MAX_INSTR - 1, ed.ei_num + 1);
                    if (ed.ei_pos < 10) {
                        int hv = hex_val(k);
                        if (hv >= 0) {
                            if (ed.ei_pos == 9) {
                                // Gate Off Length (00..0F directly editable!)
                                ins.smart.gate_len = static_cast<uint8_t>(hv & 0x0F);
                                ed.ei_col = 1;
                            } else {
                                uint8_t* ptrs[9] = {
                                    &ins.ad, &ins.sr, &ins.ptr[WTBL], &ins.ptr[PTBL], &ins.ptr[FTBL],
                                    &ins.ptr[STBL], &ins.vibdelay, &ins.gatetimer, &ins.firstwave
                                };
                                uint8_t& v = *ptrs[ed.ei_pos];
                                if (ed.ei_col == 0) v = static_cast<uint8_t>((v & 0x0F) | (hv << 4));
                                else                v = static_cast<uint8_t>((v & 0xF0) | hv);
                                ed.ei_col ^= 1;
                            }
                        }
                    } else {
                        size_t len = std::strlen(ins.name);
                        if (k == SDLK_BACKSPACE && len > 0) ins.name[len - 1] = 0;
                        else if (k >= 32 && k < 127 && len < MAX_INSTRNAMELEN) {
                            ins.name[len] = static_cast<char>(std::toupper((unsigned char)k));
                            ins.name[len + 1] = 0;
                        }
                    }
                } else if (ed.mode == EDIT_TABLES) {
                    if (k == SDLK_RETURN && ed.et_num == FTBL) {
                        flt_win->open(ed.et_pos);
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "VIRTUAL FILTER VIEW - FTBL %02X", ed.et_pos + 1);
                        ed.set_msg(buf);
                        continue;
                    }
                    if (k == SDLK_UP)   { ed.et_pos--; clamp_table_view(ed); }
                    if (k == SDLK_DOWN) { ed.et_pos++; clamp_table_view(ed); }
                    if (k == SDLK_LEFT) {
                        if (ed.et_col > 0) ed.et_col--;
                        else { ed.et_num = (ed.et_num + 3) % 4; ed.et_col = 3; }
                    }
                    if (k == SDLK_RIGHT) {
                        if (ed.et_col < 3) ed.et_col++;
                        else { ed.et_num = (ed.et_num + 1) % 4; ed.et_col = 0; }
                    }
                    int hv = hex_val(k);
                    if (hv >= 0) {
                        uint8_t& v = (ed.et_col < 2) ? song.ltable[ed.et_num][ed.et_pos] : song.rtable[ed.et_num][ed.et_pos];
                        if ((ed.et_col & 1) == 0) v = static_cast<uint8_t>((v & 0x0F) | (hv << 4));
                        else                      v = static_cast<uint8_t>((v & 0xF0) | hv);
                        ed.et_col = (ed.et_col + 1) & 3;
                    }
                } else if (ed.mode == EDIT_SMART) {
                    if (k == SDLK_UP)   ed.sm_pos = (ed.sm_pos + 27) % 28;
                    if (k == SDLK_DOWN) ed.sm_pos = (ed.sm_pos + 1) % 28;
                    if (k == SDLK_LEFT || k == SDLK_RIGHT) {
                        if (ed.sm_pos == 27) {
                            player.set_filter_per_instr(!player.filter_per_instr());
                            ed.set_msg(player.filter_per_instr() ? "FILTER PER INSTRUMENT: YES" : "FILTER PER INSTRUMENT: NO (GT2)");
                        } else {
                            int d = (k == SDLK_LEFT) ? (shift ? -4 : -1) : (shift ? 4 : 1);
                            adjust_smart_field(song.instr[ed.ei_num].smart, ed.sm_pos, d);
                        }
                    }
                    if (k == SDLK_PAGEUP)   ed.ei_num = std::max(1, ed.ei_num - 1);
                    if (k == SDLK_PAGEDOWN) ed.ei_num = std::min(MAX_INSTR - 1, ed.ei_num + 1);
                } else if (ed.mode == EDIT_NAMES) {
                    char* target = (ed.en_pos == 0) ? song.name : ((ed.en_pos == 1) ? song.author : song.copyright);
                    if (k == SDLK_UP)   ed.en_pos = (ed.en_pos + 2) % 3;
                    if (k == SDLK_DOWN) ed.en_pos = (ed.en_pos + 1) % 3;
                    size_t len = std::strlen(target);
                    if (k == SDLK_BACKSPACE && len > 0) target[len - 1] = 0;
                    else if (k >= 32 && k < 127 && len < MAX_STR) {
                        target[len] = static_cast<char>(std::toupper((unsigned char)k));
                        target[len + 1] = 0;
                    }
                }
            }
        }

        ed.flash_cnt++;
        if (ed.flash_cnt >= 6) {
            ed.flash_cnt = 0;
            ed.flash_idx = (ed.flash_idx + 1) & 3;
        }
        if (ed.msg_timer > 0) {
            ed.msg_timer--;
            if (ed.msg_timer == 0) ed.set_msg("READY");
        }

        draw_ui(scr, song, player, audio, ed);
        if (flt_win->is_open()) {
            flt_win->render(song, player);
        }
        SDL_Delay(16);
    }

    flt_win->close();

    audio.shutdown();
    scr.shutdown();
    SDL_Quit();
    return 0;
}
