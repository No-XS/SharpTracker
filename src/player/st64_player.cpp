#include "st64_player.h"
#include <algorithm>
#include <cmath>

namespace st64 {

// Exact 16-bit SID frequency tables (C-0 .. G#7, 93 entries)
static const uint16_t kFreqPal[96] = {
    0x0116, 0x0127, 0x0138, 0x014B, 0x015F, 0x0174, 0x018A, 0x01A1, 0x01BA, 0x01D4, 0x01F0, 0x020E,
    0x022D, 0x024E, 0x0271, 0x0296, 0x02BE, 0x02E8, 0x0314, 0x0343, 0x0374, 0x03A9, 0x03E1, 0x041C,
    0x045A, 0x049C, 0x04E2, 0x052D, 0x057C, 0x05CF, 0x0628, 0x0685, 0x06E8, 0x0752, 0x07C1, 0x0837,
    0x08B4, 0x0939, 0x09C5, 0x0A5A, 0x0AF7, 0x0B9E, 0x0C4F, 0x0D0A, 0x0DD1, 0x0EA3, 0x0F82, 0x106E,
    0x1168, 0x1271, 0x138A, 0x14B3, 0x15EE, 0x173C, 0x189E, 0x1A15, 0x1BA2, 0x1D46, 0x1F04, 0x20DC,
    0x22D0, 0x24E2, 0x2714, 0x2967, 0x2BDD, 0x2E79, 0x313C, 0x3429, 0x3744, 0x3A8D, 0x3E08, 0x41B8,
    0x45A1, 0x49C5, 0x4E28, 0x52CD, 0x57BA, 0x5CF1, 0x6278, 0x6853, 0x6E87, 0x751A, 0x7C10, 0x8371,
    0x8B42, 0x9389, 0x9C4F, 0xA59B, 0xAF74, 0xB9E2, 0xC4F0, 0xD0A6, 0xDD0E, 0xEA33, 0xF820, 0xFFFF
};

static const uint16_t kFreqNtsc[96] = {
    0x010C, 0x011C, 0x012D, 0x013E, 0x0151, 0x0166, 0x017B, 0x0191, 0x01A9, 0x01C3, 0x01DD, 0x01FA,
    0x0218, 0x0238, 0x025A, 0x027D, 0x02A3, 0x02CB, 0x02F6, 0x0323, 0x0353, 0x0386, 0x03BB, 0x03F4,
    0x0430, 0x0470, 0x04B4, 0x04FB, 0x0547, 0x0597, 0x05EC, 0x0646, 0x06A6, 0x070B, 0x0776, 0x07E8,
    0x0861, 0x08E1, 0x0968, 0x09F7, 0x0A8F, 0x0B30, 0x0BDA, 0x0C8E, 0x0D4E, 0x0E18, 0x0EEF, 0x0FD2,
    0x10C3, 0x11C2, 0x12D0, 0x13EE, 0x151E, 0x1660, 0x17B5, 0x191D, 0x1A9C, 0x1C31, 0x1DDE, 0x1FA4,
    0x2187, 0x2385, 0x25A1, 0x27DD, 0x2A3C, 0x2CC0, 0x2F6B, 0x323B, 0x3539, 0x3863, 0x3BBD, 0x3F49,
    0x430E, 0x470B, 0x4B42, 0x4FBA, 0x5478, 0x5980, 0x5ED6, 0x6477, 0x6A72, 0x70C6, 0x777A, 0x7E92,
    0x861C, 0x8E16, 0x9685, 0x9F75, 0xA8F1, 0xB300, 0xBDAC, 0xC8EE, 0xD4E5, 0xE18D, 0xEEF4, 0xFD25
};

static const int8_t kSineLut64[64] = {
    0, 12, 25, 37, 49, 60, 71, 81, 90, 98, 106, 112, 117, 122, 125, 126,
    127, 126, 125, 122, 117, 112, 106, 98, 90, 81, 71, 60, 49, 37, 25, 12,
    0, -12, -25, -37, -49, -60, -71, -81, -90, -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98, -90, -81, -71, -60, -49, -37, -25, -12
};

// Arp chord definitions (up to 4 semitones, len)
struct ArpDef { uint8_t len; int8_t steps[4]; };
static const ArpDef kArpDefs[ARP_COUNT] = {
    {1, {0, 0, 0, 0}},     // OFF
    {3, {0, 4, 7, 0}},     // MAJ
    {3, {0, 3, 7, 0}},     // MIN
    {4, {0, 4, 7, 11}},    // MAJ7
    {4, {0, 3, 7, 10}},    // MIN7
    {3, {0, 2, 7, 0}},     // SUS2
    {3, {0, 5, 7, 0}},     // SUS4
    {3, {0, 3, 6, 0}},     // DIM
    {3, {0, 4, 8, 0}},     // AUG
    {3, {0, 7, 12, 0}},    // PWR5
    {2, {0, 12, 0, 0}},    // OCT
    {4, {0, 4, 7, 12}},    // CUSTOM (replaced by instr.smart.arp_custom)
};

// Scale bitmasks (bit 0=C .. bit 11=B)
static const uint16_t kScaleMasks[SCALE_COUNT] = {
    0x0FFF, // Chromatic
    0x0AB5, // Major: C D E F G A B
    0x05AD, // Natural Minor: C D D# F G G# A#
    0x06AD, // Dorian: C D D# F G A A#
    0x05AB, // Phrygian: C C# D# F G G# A#
    0x09AD, // Harmonic Minor: C D D# F G G# B
    0x04A9, // Pentatonic Minor: C D# F G A#
    0x0295, // Pentatonic Major: C D E G A
};

static const char* kNoteNames[96] = {
    "C-0","C#0","D-0","D#0","E-0","F-0","F#0","G-0","G#0","A-0","A#0","B-0",
    "C-1","C#1","D-1","D#1","E-1","F-1","F#1","G-1","G#1","A-1","A#1","B-1",
    "C-2","C#2","D-2","D#2","E-2","F-2","F#2","G-2","G#2","A-2","A#2","B-2",
    "C-3","C#3","D-3","D#3","E-3","F-3","F#3","G-3","G#3","A-3","A#3","B-3",
    "C-4","C#4","D-4","D#4","E-4","F-4","F#4","G-4","G#4","A-4","A#4","B-4",
    "C-5","C#5","D-5","D#5","E-5","F-5","F#5","G-5","G#5","A-5","A#5","B-5",
    "C-6","C#6","D-6","D#6","E-6","F-6","F#6","G-6","G#6","A-6","A#6","B-6",
    "C-7","C#7","D-7","D#7","E-7","F-7","F#7","G-7","G#7","...","---","+++"
};

Player::Player() {
    reset_runtime();
}

void Player::set_song(Song* s) {
    song_ = s;
    stop();
}

uint16_t Player::note_freq(int note, bool ntsc) {
    if (note < FIRSTNOTE) note = FIRSTNOTE;
    if (note > LASTNOTE)  note = LASTNOTE;
    int idx = note - FIRSTNOTE;
    return ntsc ? kFreqNtsc[idx] : kFreqPal[idx];
}

const char* Player::note_name(uint8_t note) {
    if (note == ENDPATT) return "END";
    if (note == REST)    return "...";
    if (note == KEYOFF)  return "---";
    if (note == KEYON)   return "+++";
    if (note < FIRSTNOTE || note > LASTNOTE) return "???";
    return kNoteNames[note - FIRSTNOTE];
}

const char* Player::arp_preset_name(uint8_t p) {
    static const char* names[ARP_COUNT] = {
        "OFF", "MAJ", "MIN", "MAJ7", "MIN7", "SUS2", "SUS4", "DIM", "AUG", "PWR5", "OCT", "CUST"
    };
    return (p < ARP_COUNT) ? names[p] : "???";
}

const char* Player::scale_name(uint8_t sc) {
    static const char* names[SCALE_COUNT] = {
        "CHROM", "MAJOR", "MINOR", "DORIAN", "PHRYG", "HARM.M", "PENT.m", "PENT.M"
    };
    return (sc < SCALE_COUNT) ? names[sc] : "???";
}

const char* Player::filter_curve_name(uint8_t c) {
    static const char* names[FCURVE_COUNT] = { "OFF", "LIN", "EXP", "SNAP" };
    return (c < FCURVE_COUNT) ? names[c] : "???";
}

const char* Player::pw_lfo_name(uint8_t sh) {
    static const char* names[PW_LFO_COUNT] = { "OFF", "TRI", "SINE", "SAW", "SQR", "S&H" };
    return (sh < PW_LFO_COUNT) ? names[sh] : "???";
}

const char* Player::filter_mode_name(uint8_t m) {
    static const char* names[8] = { "OFF", "LP", "BP", "LP+BP", "HP", "NOTCH", "BP+HP", "ALL" };
    return names[m & 7];
}

const char* Player::hr_mode_name(uint8_t m) {
    static const char* names[HR_COUNT] = { "OFF", "TEST", "41HR", "TAKI" };
    return (m < HR_COUNT) ? names[m] : "???";
}

void Player::reset_runtime() {
    shadow_.reset();
    for (int c = 0; c < MAX_CHN; ++c) {
        bool old_mute = chn_[c].mute;
        chn_[c] = ChannelState{};
        chn_[c].mute = old_mute;
        chn_[c].tempo = song_ ? song_->default_tempo : 6;
        chn_[c].smart_lfsr = static_cast<uint16_t>(0xACE1 + c * 0x1337);
    }
    flt_cutoff_ = 0x0400;
    flt_ctrl_ = 0x00;
    flt_type_ = 0x10;
    master_vol_ = 0x0F;
    flt_ptr_ = 0;
    flt_time_ = 0;
    flt_owner_ = 0;
    smart_flt_offset_ = 0;
    subtick_in_frame_ = 0;
    funk_idx_ = 0;
    use_funk_ = false;
    perf_ = PerfStats{};
}

void Player::play_song(int subsong, int start_order_pos) {
    if (!song_) return;
    reset_runtime();
    subsong_ = std::clamp(subsong, 0, MAX_SONGS - 1);
    patt_loop_ = false;
    playing_ = true;

    for (int c = 0; c < MAX_CHN; ++c) {
        int pos = std::clamp(start_order_pos, 0, std::max(0, song_->order_len[subsong_][c] - 1));
        chn_[c].song_ptr = static_cast<uint8_t>(pos);
        chn_[c].patt_ptr = 0;
        chn_[c].tick = 0;
        chn_[c].advance = true;
        chn_[c].repeat_cnt = 0;
        chn_[c].transpose = 0;

        // Resolve initial orderlist entry (skipping R/trans markers)
        int guard = 0;
        while (guard++ < 32) {
            uint8_t entry = song_->order[subsong_][c][chn_[c].song_ptr];
            if (entry == LOOPSONG) {
                chn_[c].song_ptr = 0;
                continue;
            }
            if (entry >= TRANSUP) {
                chn_[c].transpose = static_cast<int8_t>(entry & 0x0F);
                chn_[c].song_ptr++;
                continue;
            }
            if (entry >= TRANSDOWN) {
                chn_[c].transpose = static_cast<int8_t>(-(16 - (entry & 0x0F)));
                chn_[c].song_ptr++;
                continue;
            }
            if (entry >= REPEAT) {
                chn_[c].repeat_cnt = static_cast<uint8_t>((entry & 0x0F) + 1);
                chn_[c].song_ptr++;
                continue;
            }
            chn_[c].patt_num = entry;
            chn_[c].song_ptr++;
            break;
        }
    }
}

void Player::play_pattern(int patt_num) {
    if (!song_) return;
    reset_runtime();
    patt_loop_ = true;
    loop_patt_ = std::clamp(patt_num, 0, MAX_PATT - 1);
    playing_ = true;
    for (int c = 0; c < MAX_CHN; ++c) {
        chn_[c].patt_num = static_cast<uint8_t>(loop_patt_);
        chn_[c].patt_ptr = 0;
        chn_[c].tick = 0;
        chn_[c].advance = true;
    }
}

void Player::stop() {
    playing_ = false;
    patt_loop_ = false;
    flt_ptr_ = 0;
    flt_time_ = 0;
    for (int c = 0; c < MAX_CHN; ++c) {
        chn_[c].gate = 0xFE;
        chn_[c].hr_timer = 0;
        chn_[c].ptr[WTBL] = 0;
        chn_[c].ptr[PTBL] = 0;
        chn_[c].ptr[FTBL] = 0;
        chn_[c].wave = 0;
        chn_[c].smart_flt_env = 0;
        shadow_.regs[c * 7 + 4] = 0x00;
        shadow_.regs[c * 7 + 5] = 0x00;
        shadow_.regs[c * 7 + 6] = 0x00;
    }
    shadow_.regs[0x17] = 0x00;
    shadow_.regs[0x18] = 0x00; // silence completely when stopped
}

void Player::toggle_mute(int c) {
    if (c < 0 || c >= MAX_CHN) return;
    chn_[c].mute = !chn_[c].mute;
    if (chn_[c].mute) {
        shadow_.regs[c * 7 + 4] &= 0xFE;
    }
}

void Player::jam_note(int c, uint8_t note, uint8_t instr_num) {
    if (!song_ || c < 0 || c >= MAX_CHN) return;
    if (note < FIRSTNOTE || note > LASTNOTE) return;
    trigger_note(c, note, instr_num);
}

void Player::jam_release(int c) {
    if (c < 0 || c >= MAX_CHN) return;
    chn_[c].gate = 0xFE;
}

uint8_t Player::apply_scale_lock(uint8_t note, uint8_t scale, uint8_t root) const {
    if (scale == SCALE_CHROM || scale >= SCALE_COUNT) return note;
    int rel = (static_cast<int>(note) - FIRSTNOTE - root);
    int pc = ((rel % 12) + 12) % 12;
    uint16_t mask = kScaleMasks[scale];
    if ((mask >> pc) & 1) return note;
    // Snap to nearest lower scale degree, or +1 if none
    for (int d = 1; d <= 2; ++d) {
        if ((mask >> ((pc - d + 12) % 12)) & 1) {
            return static_cast<uint8_t>(std::clamp(static_cast<int>(note) - d, (int)FIRSTNOTE, (int)LASTNOTE));
        }
        if ((mask >> ((pc + d) % 12)) & 1) {
            return static_cast<uint8_t>(std::clamp(static_cast<int>(note) + d, (int)FIRSTNOTE, (int)LASTNOTE));
        }
    }
    return note;
}

void Player::trigger_note(int c, uint8_t note, uint8_t instr_num) {
    ChannelState& ch = chn_[c];
    instr_num = static_cast<uint8_t>(std::clamp((int)instr_num, 0, MAX_INSTR - 1));
    const Instrument& ins = song_->instr[instr_num];

    ch.instr_num = instr_num;
    ch.base_note = note;
    ch.note = note;
    ch.last_note = note;
    ch.target_freq = note_freq(note, song_->ntsc != 0);
    ch.gate = 0xFF;
    ch.note_ticks = 0;
    ch.wave = ins.firstwave & 0xFE;
    ch.vib_timer = ins.vibdelay;
    ch.vib_pos = 0;
    ch.vib_param = ins.ptr[STBL];
    ch.freq_slide = 0;

    // Load table pointers (1-based)
    ch.ptr[WTBL] = ins.ptr[WTBL];
    ch.ptr[PTBL] = ins.ptr[PTBL];
    ch.ptr[FTBL] = ins.ptr[FTBL];
    ch.wave_time = 0;
    ch.pulse_time = 0;

    if (ins.ptr[FTBL]) {
        // Optional TDT-style per-instrument filter ownership (toggle in Shift+F10)
        if (flt_per_instr_) {
            flt_owner_ = static_cast<uint8_t>(c);
            flt_ctrl_ = static_cast<uint8_t>((flt_ctrl_ & 0xF0) | (1u << c));
        }
        flt_ptr_ = ins.ptr[FTBL];
        flt_time_ = 0;
    }

    // Per-instrument Hard Restart (OFF / TEST / 41HR / TAKI)
    uint8_t hrm = ins.smart.hr_mode;
    if (hrm == HR_OFF || ins.smart.hr_ticks == 0) {
        ch.hr_timer = 0;
        ch.just_triggered = false;
        ch.freq = ch.target_freq;
        shadow_.regs[c * 7 + 5] = ins.ad;
        shadow_.regs[c * 7 + 6] = ins.sr;
    } else if (hrm == HR_TAKI) {
        // Pre-note lookahead HR_TAKI already ran the 2-step drain ($08 + 00/00) -> spike ($40 + 0F/00)
        // in the 2 ticks BEFORE this note, so fire immediately with 0 ms latency!
        ch.hr_timer = 0;
        ch.just_triggered = false;
        ch.freq = ch.target_freq;
        shadow_.regs[c * 7 + 5] = ins.ad;
        shadow_.regs[c * 7 + 6] = ins.sr;
    } else if (hrm == HR_41) {
        // Classic $41 pulse hard restart: keep gate OFF (bit 0 = 0) during HR tick
        // so the real note produces a guaranteed 0->1 GATE rising edge in reSID/SID!
        ch.hr_timer = ins.smart.hr_ticks;
        ch.just_triggered = true;
        shadow_.regs[c * 7 + 5] = ins.smart.hr_ad;
        shadow_.regs[c * 7 + 6] = ins.smart.hr_sr;
        shadow_.regs[c * 7 + 4] = static_cast<uint8_t>((ins.smart.hr_wave ? ins.smart.hr_wave : 0x40) & 0xFE);
    } else {
        // HR_TEST: clean $08 test-bit zero-phase reset
        ch.hr_timer = ins.smart.hr_ticks;
        ch.just_triggered = true;
        shadow_.regs[c * 7 + 5] = ins.smart.hr_ad;
        shadow_.regs[c * 7 + 6] = ins.smart.hr_sr;
        shadow_.regs[c * 7 + 4] = 0x08;
    }

    // Smart Filter trigger
    if (ins.smart.flt_route) {
        flt_owner_ = static_cast<uint8_t>(c);
        flt_ctrl_ |= (1u << c);
        flt_ctrl_ = static_cast<uint8_t>((flt_ctrl_ & 0x0F) | ((ins.smart.flt_res & 0x0F) << 4));
        if (ins.smart.flt_mode > 0) {
            flt_type_ = static_cast<uint8_t>((ins.smart.flt_mode & 0x07) << 4);
        }
        int base_cut = static_cast<int>(ins.smart.flt_cutoff) << 3;
        if (ins.smart.flt_keytrack > 0) {
            int kt = (static_cast<int>(note) - (FIRSTNOTE + 36)) * ins.smart.flt_keytrack / 8;
            base_cut += kt;
        }
        flt_cutoff_ = static_cast<uint16_t>(std::clamp(base_cut, 0, 2047));
        ch.smart_flt_env = (ins.smart.flt_curve != FCURVE_OFF) ? 2047 : 0;
    }

    // Smart Arp trigger
    ch.smart_arp_idx = 0;
    ch.smart_arp_tmr = 0;

    // Smart Pulse trigger
    ch.pulse = ins.smart.pw_base & 0x0FFF;
    if (ins.smart.pw_keytrack > 0) {
        int pw_kt = (static_cast<int>(note) - (FIRSTNOTE + 36)) * ins.smart.pw_keytrack / 2;
        ch.pulse = static_cast<uint16_t>(std::clamp(static_cast<int>(ch.pulse) + pw_kt, 0x0080, 0x0F80));
    }
    if (ins.smart.pw_reset) {
        ch.smart_pw_phase = 0;
    }
}

void Player::fetch_row(int c) {
    ChannelState& ch = chn_[c];
    if (!song_ || !ch.advance) return;

    const PatternRow& row = song_->patt[ch.patt_num][ch.patt_ptr];
    if (row.note == ENDPATT) {
        if (patt_loop_) {
            ch.patt_ptr = 0;
        } else {
            // Advance orderlist
            int guard = 0;
            while (guard++ < 32) {
                uint8_t entry = song_->order[subsong_][c][ch.song_ptr];
                if (entry == LOOPSONG) {
                    uint8_t dst = song_->order[subsong_][c][ch.song_ptr + 1];
                    ch.song_ptr = std::min<uint8_t>(dst, (uint8_t)std::max(0, song_->order_len[subsong_][c] - 1));
                    continue;
                }
                if (ch.repeat_cnt > 0) {
                    ch.repeat_cnt--;
                    ch.patt_ptr = 0;
                    break;
                }
                if (entry >= TRANSUP) {
                    ch.transpose = static_cast<int8_t>(entry & 0x0F);
                    ch.song_ptr++;
                    continue;
                }
                if (entry >= TRANSDOWN) {
                    ch.transpose = static_cast<int8_t>(-(16 - (entry & 0x0F)));
                    ch.song_ptr++;
                    continue;
                }
                if (entry >= REPEAT) {
                    ch.repeat_cnt = static_cast<uint8_t>((entry & 0x0F));
                    ch.song_ptr++;
                    continue;
                }
                ch.patt_num = entry;
                ch.patt_ptr = 0;
                ch.song_ptr++;
                break;
            }
        }
    }

    const PatternRow& cur = song_->patt[ch.patt_num][ch.patt_ptr];
    if (cur.note != ENDPATT) {
        // Handle instant pattern commands first
        uint8_t cmd = cur.cmd;
        uint8_t data = cur.data;
        ch.cmd = cmd;
        ch.cmd_data = data;

        switch (cmd) {
            case 0xE: // Funktempo (GT2 standard: Exx reads STBL row xx, 1-based!)
                if (data >= 1 && data <= MAX_TABLELEN) {
                    uint8_t idx = static_cast<uint8_t>(data - 1);
                    uint8_t t0 = song_->ltable[STBL][idx];
                    uint8_t t1 = song_->rtable[STBL][idx];
                    if (t0 >= 1 && t1 >= 1) {
                        use_funk_ = true;
                        funktempo_[0] = t0;
                        funktempo_[1] = t1;
                        funk_idx_ = 0;
                    }
                }
                break;
            case 0xF: // Set Tempo
                if (data >= 0x01 && data < 0x80) {
                    for (int k = 0; k < MAX_CHN; ++k) chn_[k].tempo = data;
                    use_funk_ = false;
                } else if (data >= 0x80) {
                    uint8_t idx = static_cast<uint8_t>((data & 0x7F));
                    if (idx > 0 && idx <= MAX_TABLELEN) idx--;
                    use_funk_ = true;
                    funktempo_[0] = song_->ltable[STBL][idx];
                    funktempo_[1] = song_->rtable[STBL][idx];
                    if (!funktempo_[0]) funktempo_[0] = 6;
                    if (!funktempo_[1]) funktempo_[1] = 6;
                    funk_idx_ = 0;
                }
                break;
            case 0xD: // Master volume
                master_vol_ = static_cast<uint8_t>(data & 0x0F);
                break;
            case 0xB: // GT2: CMD_SETFILTERCTRL; ST64 legacy: cutoff directly
                if (gt2_mode_) {
                    flt_ctrl_ = data;
                    if (!data) flt_ptr_ = 0;
                } else {
                    flt_cutoff_ = static_cast<uint16_t>(data << 3);
                }
                break;
            case 0xC: // GT2: CMD_SETFILTERCUTOFF; ST64 legacy: resonance + routing
                if (gt2_mode_) {
                    flt_cutoff_ = static_cast<uint16_t>(data << 3);
                } else {
                    flt_ctrl_ = data;
                }
                break;
            case 0xA: // Set filter table pointer
                flt_ptr_ = data;
                flt_time_ = 0;
                break;
            default:
                break;
        }

        if (cur.inst != 0) {
            ch.instr_num = static_cast<uint8_t>(std::clamp((int)cur.inst, 0, MAX_INSTR - 1));
        }

        // On a KEYOFF (---) row in pattern, immediately clear gate bit in shadow register
        if (cur.note == KEYOFF) {
            ch.gate = 0xFE;
            shadow_.regs[c * 7 + 4] &= 0xFE;
        } else if (cur.note == KEYON) {
            ch.gate = 0xFF;
        } else if (cur.note >= FIRSTNOTE && cur.note <= LASTNOTE) {
            int transposed = std::clamp(static_cast<int>(cur.note) + ch.transpose, (int)FIRSTNOTE, (int)LASTNOTE);
            if (cmd == 0x3) {
                // Tone portamento: keep gate & glide
                ch.target_freq = note_freq(transposed, song_->ntsc != 0);
                ch.base_note = static_cast<uint8_t>(transposed);
            } else {
                trigger_note(c, static_cast<uint8_t>(transposed), ch.instr_num);
            }
        }

        // Apply post-trigger overrides
        if (cmd == 0x5) shadow_.regs[c * 7 + 5] = data; // Set AD
        if (cmd == 0x6) shadow_.regs[c * 7 + 6] = data; // Set SR
        if (cmd == 0x7) ch.wave = data & 0xFE;          // Set Wave
        if (cmd == 0x8) { ch.ptr[WTBL] = data; ch.wave_time = 0; }
        if (cmd == 0x9) { ch.ptr[PTBL] = data; ch.pulse_time = 0; }

        ch.patt_ptr++;
    }
}

void Player::run_wave_table(int c, int& est_cycles) {
    ChannelState& ch = chn_[c];
    if (!song_ || ch.ptr[WTBL] == 0) return;

    est_cycles += 28;
    int guard = 0;
    while (guard++ < 8 && ch.ptr[WTBL] > 0 && ch.ptr[WTBL] <= MAX_TABLELEN) {
        uint8_t idx = static_cast<uint8_t>(ch.ptr[WTBL] - 1);
        uint8_t lt = song_->ltable[WTBL][idx];
        uint8_t rt = song_->rtable[WTBL][idx];
        if (lt == 0xFF) {
            // Jump / Stop
            ch.ptr[WTBL] = rt;
            continue;
        }
        if (lt >= 0xF0) {
            // GT2 wavetable commands (F0..FE)
            ch.ptr[WTBL]++;
            continue;
        }
        if (gt2_mode_ && lt >= 0x01 && lt <= 0x0F) {
            // In GT2, 0x01..0x0F is a DELAY (hold previous waveform & note for lt frames)
            if (ch.wave_time < lt) {
                ch.wave_time++;
                if (rt > 0x80 && rt <= 0xDF) {
                    int n = FIRSTNOTE + (rt - 0x80);
                    ch.note = static_cast<uint8_t>(std::clamp(n, (int)FIRSTNOTE, (int)LASTNOTE));
                    ch.freq = note_freq(ch.note, song_->ntsc != 0);
                } else if (rt < 0x80) {
                    int n = ch.base_note + rt;
                    ch.note = static_cast<uint8_t>(std::clamp(n, (int)FIRSTNOTE, (int)LASTNOTE));
                    ch.freq = note_freq(ch.note, song_->ntsc != 0);
                }
                break;
            }
            ch.wave_time = 0;
            ch.ptr[WTBL]++;
            continue;
        }
        // Normal wave entry: 0x01..0xEF (includes TDT $08/$09 in non-GT2 mode, and GT2 $E0..$EF silent ctrl)
        // Bit 0=0 forces gate OFF; bit 0=1 never re-opens gate after KEYOFF (---)!
        if (gt2_mode_ && lt >= 0xE0 && lt <= 0xEF) {
            ch.wave = lt & 0x0E;
            if ((lt & 0x01) == 0) {
                ch.gate = 0xFE;
            }
        } else if (lt >= 0x01 && lt <= 0xEF) {
            ch.wave = lt & 0xFE;
            if ((lt & 0x01) == 0) {
                ch.gate = 0xFE;
            }
        }
        if (rt == 0x80 && gt2_mode_) {
            // GT2: 0x80 means keep current frequency unchanged
        } else if (rt >= 0x80 && rt <= 0xDF) {
            // Absolute note (C-0 = 0x80)
            int n = FIRSTNOTE + (rt - 0x80);
            ch.note = static_cast<uint8_t>(std::clamp(n, (int)FIRSTNOTE, (int)LASTNOTE));
            ch.freq = note_freq(ch.note, song_->ntsc != 0);
        } else if (rt != 0x00 && rt < 0x80) {
            // Relative semitone offset
            int n = ch.base_note + rt;
            ch.note = static_cast<uint8_t>(std::clamp(n, (int)FIRSTNOTE, (int)LASTNOTE));
            ch.freq = note_freq(ch.note, song_->ntsc != 0);
        } else {
            ch.freq = note_freq(ch.base_note, song_->ntsc != 0);
        }
        ch.ptr[WTBL]++;
        break;
    }
}

void Player::run_tables(int c, int& est_cycles) {
    ChannelState& ch = chn_[c];
    if (!song_) return;

    // WAVE table (GT2 compatible)
    run_wave_table(c, est_cycles);

    // PULSE table (GT2 compatible)
    if (ch.ptr[PTBL] > 0) {
        est_cycles += 22;
        int guard = 0;
        while (guard++ < 4 && ch.ptr[PTBL] > 0 && ch.ptr[PTBL] <= MAX_TABLELEN) {
            uint8_t idx = static_cast<uint8_t>(ch.ptr[PTBL] - 1);
            uint8_t lt = song_->ltable[PTBL][idx];
            uint8_t rt = song_->rtable[PTBL][idx];
            if (lt == 0xFF) {
                ch.ptr[PTBL] = rt;
                continue;
            }
            if (lt >= 0x80) {
                // Set pulse width directly (high nibble from lt, low byte from rt)
                ch.pulse = static_cast<uint16_t>(((lt & 0x0F) << 8) | rt);
                ch.pulse_time = 0;
                ch.ptr[PTBL]++;
                continue;
            }
            // Modulate pulse by signed rt for lt ticks
            int8_t speed = static_cast<int8_t>(rt);
            ch.pulse = static_cast<uint16_t>((ch.pulse + speed) & 0x0FFF);
            ch.pulse_time++;
            if (ch.pulse_time >= lt) {
                ch.pulse_time = 0;
                ch.ptr[PTBL]++;
            }
            break;
        }
    }
}

void Player::run_smart_mods(int c, int& est_cycles) {
    ChannelState& ch = chn_[c];
    const SmartInstr& sm = song_->instr[ch.instr_num].smart;

    // 1) Smart Arp (scale-locked + swing + optional step hard-restart)
    if (sm.arp_preset != ARP_OFF) {
        est_cycles += 32;
        uint8_t spd = std::max<uint8_t>(1, sm.arp_speed);
        if (ch.smart_arp_idx & 1) spd = static_cast<uint8_t>(spd + sm.arp_swing);

        const ArpDef& def = kArpDefs[sm.arp_preset < ARP_COUNT ? sm.arp_preset : 0];
        int8_t semi = (sm.arp_preset == ARP_CUSTOM)
            ? sm.arp_custom[ch.smart_arp_idx % 4]
            : def.steps[ch.smart_arp_idx % def.len];

        uint8_t n = static_cast<uint8_t>(std::clamp(static_cast<int>(ch.base_note) + semi, (int)FIRSTNOTE, (int)LASTNOTE));
        n = apply_scale_lock(n, sm.arp_scale, sm.arp_root);
        ch.note = n;
        ch.freq = note_freq(n, song_->ntsc != 0);

        ch.smart_arp_tmr++;
        if (ch.smart_arp_tmr >= spd) {
            ch.smart_arp_tmr = 0;
            uint8_t len = (sm.arp_preset == ARP_CUSTOM) ? 4 : def.len;
            ch.smart_arp_idx = static_cast<uint8_t>((ch.smart_arp_idx + 1) % len);
            if (sm.arp_hr) {
                shadow_.regs[c * 7 + 4] &= 0xFE;
            }
        }
    }

    // 2) Smart Pulse LFO
    if (sm.pw_lfo_shape != PW_LFO_OFF && sm.pw_lfo_dep > 0) {
        est_cycles += 26;
        int16_t mod = 0;
        uint8_t ph = ch.smart_pw_phase;
        switch (sm.pw_lfo_shape) {
            case PW_LFO_TRI:
                mod = (ph < 128) ? static_cast<int16_t>((ph - 64) * 2)
                                 : static_cast<int16_t>((192 - ph) * 2);
                break;
            case PW_LFO_SINE:
                mod = kSineLut64[(ph >> 2) & 63];
                break;
            case PW_LFO_SAW:
                mod = static_cast<int16_t>(static_cast<int8_t>(ph));
                break;
            case PW_LFO_SQR:
                mod = (ph < 128) ? 127 : -127;
                break;
            case PW_LFO_SH:
                if (ph < sm.pw_lfo_spd) {
                    // Fast 16-bit Galois LFSR
                    uint16_t lsb = ch.smart_lfsr & 1;
                    ch.smart_lfsr >>= 1;
                    if (lsb) ch.smart_lfsr ^= 0xB400;
                    ch.smart_pw_sh = static_cast<int16_t>(static_cast<int8_t>(ch.smart_lfsr & 0xFF));
                }
                mod = ch.smart_pw_sh;
                break;
            default:
                break;
        }
        ch.smart_pw_phase = static_cast<uint8_t>(ch.smart_pw_phase + sm.pw_lfo_spd);
        int base_pw = static_cast<int>(sm.pw_base);
        if (sm.pw_keytrack > 0) {
            base_pw += (static_cast<int>(ch.base_note) - (FIRSTNOTE + 36)) * sm.pw_keytrack / 2;
        }
        int delta = (static_cast<int>(mod) * static_cast<int>(sm.pw_lfo_dep)) >> 3;
        ch.pulse = static_cast<uint16_t>(std::clamp(base_pw + delta, 0x0040, 0x0FC0));
    }

    // 3) Smart Filter Envelope (driven by owner voice; yields to explicit FTBL when active!)
    if (sm.flt_route && c == flt_owner_ && sm.flt_curve != FCURVE_OFF && flt_ptr_ == 0) {
        est_cycles += 30;
        int16_t env = ch.smart_flt_env;
        if (env > 0) {
            int dec = std::max<int>(1, sm.flt_env_dec);
            switch (sm.flt_curve) {
                case FCURVE_LINEAR:
                    env = static_cast<int16_t>(std::max(0, env - dec * 4));
                    break;
                case FCURVE_EXP:
                    env = static_cast<int16_t>(std::max(0, env - ((env * dec) >> 8) - 1));
                    break;
                case FCURVE_SNAPPY:
                    env = static_cast<int16_t>(std::max(0, env - ((env * dec) >> 6) - 2));
                    break;
                default:
                    break;
            }
            ch.smart_flt_env = env;
        }
        int amt = static_cast<int8_t>(sm.flt_env_amt);
        int base_cut = static_cast<int>(sm.flt_cutoff) << 3;
        if (sm.flt_keytrack > 0) {
            base_cut += (static_cast<int>(ch.base_note) - (FIRSTNOTE + 36)) * sm.flt_keytrack / 8;
        }
        int env_cut = (amt * env) >> 8; // scaled smoothly to 11-bit cutoff
        smart_flt_offset_ = static_cast<int16_t>(env_cut);
        flt_cutoff_ = static_cast<uint16_t>(std::clamp(base_cut + env_cut, 0, 2047));
    }
}

void Player::run_pattern_fx(int c, int& est_cycles) {
    ChannelState& ch = chn_[c];
    uint8_t cmd = ch.cmd;
    uint8_t data = ch.cmd_data;

    // Automatic per-instrument vibrato (GT2 STBL pointer on instrument, active when no 4xy overrides it)
    if (cmd != 0x4 && ch.vib_param > 0 && ch.vib_param <= MAX_TABLELEN) {
        est_cycles += 18;
        if (ch.vib_timer > 0) {
            ch.vib_timer--;
        } else {
            uint8_t idx = static_cast<uint8_t>(ch.vib_param - 1);
            uint8_t spd = song_->ltable[STBL][idx];
            uint8_t dep = song_->rtable[STBL][idx];
            ch.vib_pos = static_cast<uint8_t>(ch.vib_pos + spd * 4);
            int16_t lfo = kSineLut64[(ch.vib_pos >> 2) & 63];
            int32_t off = (lfo * dep) >> 3;
            ch.freq = static_cast<uint16_t>(std::clamp(static_cast<int>(note_freq(ch.note, song_->ntsc != 0)) + off, 0, 65535));
        }
    }

    if (cmd == 0) return;

    switch (cmd) {
        case 0x1: { // Portamento up
            est_cycles += 14;
            int spd = data ? song_->rtable[STBL][data] : 0;
            if (!spd) spd = data;
            ch.freq = static_cast<uint16_t>(std::min(0xFFFF, static_cast<int>(ch.freq) + spd * 4));
            break;
        }
        case 0x2: { // Portamento down
            est_cycles += 14;
            int spd = data ? song_->rtable[STBL][data] : 0;
            if (!spd) spd = data;
            ch.freq = static_cast<uint16_t>(std::max(0, static_cast<int>(ch.freq) - spd * 4));
            break;
        }
        case 0x3: { // Tone portamento
            est_cycles += 20;
            int spd = data ? data * 4 : 32;
            if (ch.freq < ch.target_freq)
                ch.freq = static_cast<uint16_t>(std::min<int>(ch.target_freq, ch.freq + spd));
            else if (ch.freq > ch.target_freq)
                ch.freq = static_cast<uint16_t>(std::max<int>(ch.target_freq, ch.freq - spd));
            break;
        }
        case 0x4: { // Vibrato
            est_cycles += 18;
            if (ch.vib_timer > 0) {
                ch.vib_timer--;
            } else {
                uint8_t spd = static_cast<uint8_t>((data >> 4) & 0x0F);
                uint8_t dep = static_cast<uint8_t>(data & 0x0F);
                ch.vib_pos = static_cast<uint8_t>(ch.vib_pos + spd * 4);
                int16_t lfo = kSineLut64[(ch.vib_pos >> 2) & 63];
                int32_t off = (lfo * dep) >> 2;
                ch.freq = static_cast<uint16_t>(std::clamp(static_cast<int>(note_freq(ch.note, song_->ntsc != 0)) + off, 0, 65535));
            }
            break;
        }
        default:
            break;
    }
}

void Player::commit_shadow(int& est_cycles) {
    // Only count SID writes that actually changed (mirrors 6502 shadow cache optimization!)
    int writes = 0;
    for (int i = 0; i < 25; ++i) {
        if (shadow_.regs[i] != shadow_.prev[i]) {
            shadow_.prev[i] = shadow_.regs[i];
            writes++;
        }
    }
    shadow_.writes_this_tick = writes;
    est_cycles += writes * 8; // STA $D4xx + branch compare average
}

bool Player::subtick(int sub_idx) {
    (void)sub_idx;
    return false;
}

void Player::tick() {
    if (!song_) return;
    int est_cycles = 42; // IRQ save/restore + dispatcher overhead

    // Track which channels execute a pre-note HR_TAKI stage this tick
    bool pre_hr_active[MAX_CHN] = {false, false, false};

    // Advance pattern rows on tick 0 when playing
    if (playing_) {
        for (int c = 0; c < MAX_CHN; ++c) {
            ChannelState& ch = chn_[c];
            uint8_t cur_tempo = use_funk_ ? funktempo_[funk_idx_ & 1] : ch.tempo;
            if (cur_tempo < 1) cur_tempo = 1;

            if (ch.tick == 0) {
                fetch_row(c);
                est_cycles += 36;
            } else {
                const PatternRow& next_row = song_->patt[ch.patt_num][ch.patt_ptr];
                if (next_row.note >= FIRSTNOTE && next_row.note <= LASTNOTE) {
                    uint8_t next_inst = (next_row.inst != 0)
                        ? static_cast<uint8_t>(std::clamp((int)next_row.inst, 0, MAX_INSTR - 1))
                        : ch.instr_num;
                    const Instrument& next_ins = song_->instr[next_inst];
                    int ticks_left = static_cast<int>(cur_tempo) - static_cast<int>(ch.tick);

                    if (next_ins.smart.hr_mode == HR_TAKI && next_row.cmd != 0x3) {
                        // Zero-latency 1-tick pre-note hard restart right BEFORE the incoming note:
                        //   ticks_left == 1: clean zero-drain + gate-OFF ($08/$40 + AD=00 / SR=00)
                        // Leaves the previous note intact until the final tick, then fires on tick 0 with 0 ms delay!
                        if (ticks_left == 1) {
                            ch.gate = 0xFE;
                            shadow_.regs[c * 7 + 5] = 0x00;
                            shadow_.regs[c * 7 + 6] = 0x00;
                            shadow_.regs[c * 7 + 4] = 0x08;
                            pre_hr_active[c] = true;
                        }
                    } else {
                        // Automatic per-instrument pre-gate-off (exact GT2 / TDT gate timer!)
                        uint8_t gt = song_->instr[ch.instr_num].gatetimer & 0x3F;
                        if (gt > 0 && ch.gate == 0xFF && ch.tick == static_cast<int8_t>(cur_tempo - std::min<uint8_t>(gt, cur_tempo - 1))) {
                            ch.gate = 0xFE;
                            shadow_.regs[c * 7 + 4] &= 0xFE;
                        }
                    }
                }
            }

            ch.tick++;
            if (ch.tick >= static_cast<int8_t>(cur_tempo)) {
                ch.tick = 0;
                if (c == 0 && use_funk_) funk_idx_ ^= 1;
            }
        }
    }

    // Run per-channel engine
    for (int c = 0; c < MAX_CHN; ++c) {
        ChannelState& ch = chn_[c];
        const Instrument& ins = song_->instr[ch.instr_num];

        if (pre_hr_active[c]) {
            // Keep pre-note HR_TAKI drain/spike alive for this tick (do not overwrite $D404/$D405/$D406)
            est_cycles += 14;
            continue;
        }

        if (ch.hr_timer > 0) {
            if (ch.just_triggered) {
                // Keep HR stage 1 alive for this entire subtick!
                ch.just_triggered = false;
                est_cycles += 12;
                continue;
            }
            ch.hr_timer--;
            // HR finished -> load real AD/SR and immediately fall through to run_tables + wave+gate!
            ch.freq = note_freq(ch.base_note, song_->ntsc != 0);
            shadow_.regs[c * 7 + 5] = ins.ad;
            shadow_.regs[c * 7 + 6] = ins.sr;
        }

        run_tables(c, est_cycles);
        run_smart_mods(c, est_cycles);
        run_pattern_fx(c, est_cycles);

        // TDT-style exact gate-off length (works even across empty rows!)
        ch.note_ticks++;
        if (ch.gate == 0xFF && ins.smart.gate_len > 0 && ch.note_ticks >= ins.smart.gate_len) {
            ch.gate = 0xFE;
            shadow_.regs[c * 7 + 4] &= 0xFE;
        }

        // Write voice registers to shadow buffer
        int base = c * 7;
        shadow_.regs[base + 0] = static_cast<uint8_t>(ch.freq & 0xFF);
        shadow_.regs[base + 1] = static_cast<uint8_t>((ch.freq >> 8) & 0xFF);
        shadow_.regs[base + 2] = static_cast<uint8_t>(ch.pulse & 0xFF);
        shadow_.regs[base + 3] = static_cast<uint8_t>((ch.pulse >> 8) & 0x0F);

        uint8_t ctrl = static_cast<uint8_t>(ch.wave & 0xFE);
        if (!ch.mute && (ch.gate & 1)) ctrl |= 0x01;
        shadow_.regs[base + 4] = ctrl;
    }

    // Global filter table runner:
    // - gt2_mode_ == true  (.sng imports): exact GT2 gplay.c single-step-per-tick machine & 8-bit delta
    // - gt2_mode_ == false (.sht songs like song2.sht): exact original ST64 chaining & 11-bit delta
    if (flt_ptr_ > 0 && flt_ptr_ <= MAX_TABLELEN) {
        est_cycles += 22;
        if (gt2_mode_) {
            uint8_t idx = static_cast<uint8_t>(flt_ptr_ - 1);
            uint8_t lt = song_->ltable[FTBL][idx];
            uint8_t rt = song_->rtable[FTBL][idx];

            // Jump / stop
            if (lt == 0xFF) {
                flt_ptr_ = rt;
                flt_time_ = 0;
            }
            if (flt_ptr_ > 0 && flt_ptr_ <= MAX_TABLELEN) {
                idx = static_cast<uint8_t>(flt_ptr_ - 1);
                lt = song_->ltable[FTBL][idx];
                rt = song_->rtable[FTBL][idx];

                if (flt_time_ == 0) {
                    if (lt >= 0x80 && lt <= 0xFE) {
                        flt_type_ = static_cast<uint8_t>(lt & 0x70);
                        uint8_t route = rt & 0x07;
                        if (route == 0 && flt_per_instr_) route = static_cast<uint8_t>(1u << flt_owner_);
                        flt_ctrl_ = static_cast<uint8_t>((rt & 0xF0) | route);
                        flt_ptr_++;
                        // GT2 allows combining type/ctrl row with ONE immediate cutoff set row (lt == 0x00)
                        if (flt_ptr_ > 0 && flt_ptr_ <= MAX_TABLELEN &&
                            song_->ltable[FTBL][flt_ptr_ - 1] == 0x00) {
                            flt_cutoff_ = static_cast<uint16_t>(song_->rtable[FTBL][flt_ptr_ - 1] << 3);
                            flt_ptr_++;
                        }
                    } else if (lt == 0x00) {
                        flt_cutoff_ = static_cast<uint16_t>(rt << 3);
                        flt_ptr_++;
                    } else {
                        // Active duration ramp (0x01..0x7F)
                        flt_time_ = lt;
                    }
                } else {
                    // Continue modulation step (GT2 delta is 8-bit $D416 units -> * 8 for 11-bit)
                    int8_t delta = static_cast<int8_t>(rt);
                    flt_cutoff_ = static_cast<uint16_t>(std::clamp(static_cast<int>(flt_cutoff_) + static_cast<int>(delta) * 8, 0, 2047));
                    flt_time_--;
                    if (flt_time_ == 0) {
                        flt_ptr_++;
                    }
                }
            }
        } else {
            int guard = 0;
            while (guard++ < 8 && flt_ptr_ > 0 && flt_ptr_ <= MAX_TABLELEN) {
                uint8_t idx = static_cast<uint8_t>(flt_ptr_ - 1);
                uint8_t lt = song_->ltable[FTBL][idx];
                uint8_t rt = song_->rtable[FTBL][idx];
                if (lt == 0xFF) {
                    flt_ptr_ = rt;
                    flt_time_ = 0;
                    continue;
                }
                if (lt == 0x00) {
                    if (rt != 0) flt_cutoff_ = static_cast<uint16_t>(rt << 3);
                    flt_ptr_++;
                    flt_time_ = 0;
                    continue;
                }
                if (lt >= 0x80 && lt <= 0xFE) {
                    flt_type_ = static_cast<uint8_t>(lt & 0x70);
                    uint8_t route = rt & 0x07;
                    if (route == 0 && flt_per_instr_) route = static_cast<uint8_t>(1u << flt_owner_);
                    flt_ctrl_ = static_cast<uint8_t>((rt & 0xF0) | route);
                    flt_ptr_++;
                    flt_time_ = 0;
                    continue;
                }
                // Active duration ramp (0x01..0x7F) - original ST64 11-bit delta
                int8_t delta = static_cast<int8_t>(rt);
                flt_cutoff_ = static_cast<uint16_t>(std::clamp(static_cast<int>(flt_cutoff_) + delta, 0, 2047));
                flt_time_++;
                if (flt_time_ >= lt) {
                    flt_time_ = 0;
                    flt_ptr_++;
                }
                break;
            }
        }
    }

        // Global SID filter & mixer registers ($D415-$D418)
    shadow_.regs[0x15] = static_cast<uint8_t>(flt_cutoff_ & 0x07);
    shadow_.regs[0x16] = static_cast<uint8_t>((flt_cutoff_ >> 3) & 0xFF);
    shadow_.regs[0x17] = flt_ctrl_;
    shadow_.regs[0x18] = static_cast<uint8_t>((flt_type_ & 0x70) | (playing_ ? (master_vol_ & 0x0F) : 0x0F));

    commit_shadow(est_cycles);

    // Update performance telemetry
    int mult = song_->multiplier ? song_->multiplier : 1;
    perf_.cycles_per_tick = est_cycles;
    perf_.cycles_per_frame = est_cycles * mult;
    perf_.rasterlines = (perf_.cycles_per_frame + PAL_CYCLES_PER_LINE - 1) / PAL_CYCLES_PER_LINE;
    if (perf_.rasterlines > perf_.peak_rasterlines)
        perf_.peak_rasterlines = perf_.rasterlines;
    perf_.sid_writes = shadow_.writes_this_tick;

    subtick_in_frame_ = (subtick_in_frame_ + 1) % mult;
}

void Player::load_demo_song(Song& s) {
    s = Song{};
    std::strncpy(s.name, "DRAXISH SID ANTHEM", MAX_STR);
    std::strncpy(s.author, "TAKI/DRAX ST64", MAX_STR);
    std::strncpy(s.copyright, "2026 NATURAL ST64", MAX_STR);
    s.multiplier = 1; // Classic 1x speed (50Hz PAL)
    s.sid_model = 1;  // MOS 8580
    s.default_tempo = 6; // Driving ~125 BPM groove

    // STBL row 01 ready for optional E01 swing (07/05)
    // STBL row 02 for singing C64 lead vibrato (speed=04, depth=08)
    s.ltable[STBL][0] = 0x07;
    s.rtable[STBL][0] = 0x05;
    s.ltable[STBL][1] = 0x04;
    s.rtable[STBL][1] = 0x08;

    // -------------------------------------------------------------------------
    // WTBL LAYOUT (1-based GT2 pointers):
    //   01..05 : KICK+BASS combo (noise click -> tri punch -> pulse bass note!)
    //   06..13 : s02 HIHAT / TOKJE (DE/DF shimmer)
    //   14..19 : s08 SNARE (crack -> pulse -> wire -> gate off)
    //   27..31 (1B) : MIN7 arp (0,3,7,A)
    //   32..36 (20) : MAJ7 arp (0,4,7,B)
    //   37..40 (25) : MAJ  arp (0,4,7)
    // -------------------------------------------------------------------------
    // 01..05: KICK+BASS (frames 0..2 = kick transient, frame 3 = filtered bass note!)
    s.ltable[WTBL][0] = 0x09; s.rtable[WTBL][0] = 0x00; // HR reset
    s.ltable[WTBL][1] = 0x81; s.rtable[WTBL][1] = 0xD2; // crisp noise click
    s.ltable[WTBL][2] = 0x11; s.rtable[WTBL][2] = 0xA8; // tri punch drop
    s.ltable[WTBL][3] = 0x41; s.rtable[WTBL][3] = 0x00; // -> morphs straight into bass note!
    s.ltable[WTBL][4] = 0xFF; s.rtable[WTBL][4] = 0x00; // stop (holds bass note)

    // 06..13: s02 HAT / TOKJE
    s.ltable[WTBL][5]  = 0x09; s.rtable[WTBL][5]  = 0x00;
    s.ltable[WTBL][6]  = 0x81; s.rtable[WTBL][6]  = 0xDE;
    s.ltable[WTBL][7]  = 0x81; s.rtable[WTBL][7]  = 0xDF;
    s.ltable[WTBL][8]  = 0x81; s.rtable[WTBL][8]  = 0xDE;
    s.ltable[WTBL][9]  = 0x81; s.rtable[WTBL][9]  = 0xDF;
    s.ltable[WTBL][10] = 0x80; s.rtable[WTBL][10] = 0xDE; // crisp gate off
    s.ltable[WTBL][11] = 0xFF; s.rtable[WTBL][11] = 0x00;

    // 14..19: s08 SNARE
    s.ltable[WTBL][13] = 0x09; s.rtable[WTBL][13] = 0x00;
    s.ltable[WTBL][14] = 0x81; s.rtable[WTBL][14] = 0xCC; // crack
    s.ltable[WTBL][15] = 0x41; s.rtable[WTBL][15] = 0xAC; // pulse body
    s.ltable[WTBL][16] = 0x81; s.rtable[WTBL][16] = 0xCC; // wire
    s.ltable[WTBL][17] = 0x80; s.rtable[WTBL][17] = 0xC3; // gate off
    s.ltable[WTBL][18] = 0xFF; s.rtable[WTBL][18] = 0x00;

    // 27..31 (1B): MIN7 arp
    s.ltable[WTBL][26] = 0x41; s.rtable[WTBL][26] = 0x00;
    s.ltable[WTBL][27] = 0x00; s.rtable[WTBL][27] = 0x03;
    s.ltable[WTBL][28] = 0x00; s.rtable[WTBL][28] = 0x07;
    s.ltable[WTBL][29] = 0x00; s.rtable[WTBL][29] = 0x0A;
    s.ltable[WTBL][30] = 0xFF; s.rtable[WTBL][30] = 27;

    // 32..36 (20): MAJ7 arp
    s.ltable[WTBL][31] = 0x41; s.rtable[WTBL][31] = 0x00;
    s.ltable[WTBL][32] = 0x00; s.rtable[WTBL][32] = 0x04;
    s.ltable[WTBL][33] = 0x00; s.rtable[WTBL][33] = 0x07;
    s.ltable[WTBL][34] = 0x00; s.rtable[WTBL][34] = 0x0B;
    s.ltable[WTBL][35] = 0xFF; s.rtable[WTBL][35] = 32;

    // 37..40 (25): MAJ arp
    s.ltable[WTBL][36] = 0x41; s.rtable[WTBL][36] = 0x00;
    s.ltable[WTBL][37] = 0x00; s.rtable[WTBL][37] = 0x04;
    s.ltable[WTBL][38] = 0x00; s.rtable[WTBL][38] = 0x07;
    s.ltable[WTBL][39] = 0xFF; s.rtable[WTBL][39] = 37;

    // -------------------------------------------------------------------------
    // INSTRUMENTS
    //   CH1: 01 (KICK+BASS) & 05 (FILTER BASS) -> BOTH routed through LP filter!
    //   CH2: 02 (TOK/HAT), 04 (SNARE), 06 (STACC ARP using WTBL 1B/20/25)
    //   CH3: 07 (SINGING LEAD), 08 (INTRO/BRIDGE PLUCK)
    // -------------------------------------------------------------------------
    {
        Instrument& ins = s.instr[1];
        std::strncpy(ins.name, "KICK+BASS (F)", MAX_INSTRNAMELEN);
        ins.ad = 0x00; ins.sr = 0x95;
        ins.firstwave = 0x09;
        ins.ptr[WTBL] = 1;
        ins.smart.hr_mode = HR_OFF; ins.smart.hr_ticks = 0;
        ins.smart.wtbl_mult = 2; // 2x (100Hz) crisp kick transient while song stays at 1x!
        ins.smart.flt_route = 1; ins.smart.flt_mode = 1; // LP
        ins.smart.flt_res = 0x06; ins.smart.flt_cutoff = 0x26;
        ins.smart.flt_env_amt = 88; ins.smart.flt_env_dec = 22;
        ins.smart.flt_curve = FCURVE_SNAPPY; ins.smart.flt_keytrack = 14;
        ins.smart.pw_base = 0x0640; ins.smart.pw_lfo_shape = PW_LFO_TRI;
        ins.smart.pw_lfo_spd = 4; ins.smart.pw_lfo_dep = 18;
    }
    {
        Instrument& ins = s.instr[2];
        std::strncpy(ins.name, "NB TOK/HAT s02", MAX_INSTRNAMELEN);
        ins.ad = 0x02; ins.sr = 0x07;
        ins.firstwave = 0x09;
        ins.ptr[WTBL] = 6;
        ins.smart.hr_mode = HR_OFF; ins.smart.hr_ticks = 0;
    }
    {
        Instrument& ins = s.instr[4];
        std::strncpy(ins.name, "NB SNARE s08", MAX_INSTRNAMELEN);
        ins.ad = 0x00; ins.sr = 0xE7;
        ins.firstwave = 0x09;
        ins.ptr[WTBL] = 14;
        ins.smart.hr_mode = HR_OFF; ins.smart.hr_ticks = 0;
        ins.smart.pw_base = 0x0800;
    }
    {
        Instrument& ins = s.instr[5];
        std::strncpy(ins.name, "FILTER BASS", MAX_INSTRNAMELEN);
        ins.ad = 0x07; ins.sr = 0x74;
        ins.firstwave = 0x41;
        ins.smart.hr_mode = HR_41; ins.smart.hr_ticks = 1; ins.smart.hr_wave = 0x40;
        ins.smart.flt_route = 1; ins.smart.flt_mode = 1; // LP
        ins.smart.flt_res = 0x06; ins.smart.flt_cutoff = 0x26;
        ins.smart.flt_env_amt = 84; ins.smart.flt_env_dec = 22;
        ins.smart.flt_curve = FCURVE_SNAPPY; ins.smart.flt_keytrack = 14;
        ins.smart.pw_base = 0x0600; ins.smart.pw_lfo_shape = PW_LFO_TRI;
        ins.smart.pw_lfo_spd = 4; ins.smart.pw_lfo_dep = 18;
        ins.smart.pw_reset = 1;
    }
    {
        Instrument& ins = s.instr[6];
        std::strncpy(ins.name, "STACC WTBL ARP", MAX_INSTRNAMELEN);
        ins.ad = 0x06; ins.sr = 0x77; // tight staccato with musical release
        ins.firstwave = 0x41;
        ins.ptr[WTBL] = 27;
        ins.smart.hr_mode = HR_TEST; ins.smart.hr_ticks = 1;
        ins.smart.arp_preset = ARP_OFF; // uses WTBL 1B / 20 / 25!
        ins.smart.pw_base = 0x0800; ins.smart.pw_lfo_shape = PW_LFO_SINE;
        ins.smart.pw_lfo_spd = 5; ins.smart.pw_lfo_dep = 20;
    }
    {
        Instrument& ins = s.instr[7];
        std::strncpy(ins.name, "DRAX LEAD", MAX_INSTRNAMELEN);
        ins.ad = 0x09; ins.sr = 0x66; // softer sustain (6) so it sits sweetly in the mix!
        ins.firstwave = 0x41;
        ins.ptr[STBL] = 2;  // singing vibrato from STBL row 02
        ins.vibdelay = 6;   // brief clean attack before vibrato blooms
        ins.smart.hr_mode = HR_TEST; ins.smart.hr_ticks = 1;
        ins.smart.pw_base = 0x0580; ins.smart.pw_lfo_shape = PW_LFO_SINE;
        ins.smart.pw_lfo_spd = 5; ins.smart.pw_lfo_dep = 36;
        ins.smart.pw_keytrack = 10; ins.smart.pw_reset = 1;
    }
    {
        Instrument& ins = s.instr[8];
        std::strncpy(ins.name, "LEAD PLUCK", MAX_INSTRNAMELEN);
        ins.ad = 0x06; ins.sr = 0x45;
        ins.firstwave = 0x41;
        ins.smart.hr_mode = HR_41; ins.smart.hr_ticks = 1; ins.smart.hr_wave = 0x40;
        ins.smart.pw_base = 0x0500; ins.smart.pw_lfo_shape = PW_LFO_TRI;
        ins.smart.pw_lfo_spd = 6; ins.smart.pw_lfo_dep = 24;
    }

    auto endp = [&](int p) { s.patt[p][64] = {ENDPATT, 0, 0, 0}; };
    auto fill_bass = [&](int p, const uint8_t roots[4], bool kick_combo, bool driving) {
        for (int bar = 0; bar < 4; ++bar) {
            int r = bar * 16;
            uint8_t lo = roots[bar];
            uint8_t hi = static_cast<uint8_t>(lo + 12);
            s.patt[p][r + 0]  = {lo, static_cast<uint8_t>(kick_combo ? 1 : 5), 0, 0}; // KICK+BASS!
            if (driving) s.patt[p][r + 2] = {hi, 5, 0, 0};
            s.patt[p][r + 4]  = {hi, 5, 0, 0};
            s.patt[p][r + 6]  = {lo, static_cast<uint8_t>(kick_combo ? 1 : 5), 0, 0};
            s.patt[p][r + 8]  = {lo, static_cast<uint8_t>(kick_combo ? 1 : 5), 0, 0};
            if (driving) s.patt[p][r + 10] = {hi, 5, 0, 0};
            s.patt[p][r + 12] = {hi, 5, 0, 0};
            s.patt[p][r + 14] = {static_cast<uint8_t>(lo + (bar == 3 ? 2 : 0)), 5, 0, 0};
            s.patt[p][r + 15] = {KEYOFF, 0, 0, 0};
        }
        endp(p);
    };
    auto fill_ch2_arp_drum = [&](int p, const uint8_t chord_notes[4], const uint8_t chord_tbl[4], bool with_snare, bool build_roll) {
        for (int bar = 0; bar < 4; ++bar) {
            int r = bar * 16;
            uint8_t cn = chord_notes[bar];
            uint8_t ct = chord_tbl[bar];
            // Classic C64 CH2: Staccato ARP + TOK + SNARE interleaved!
            s.patt[p][r + 0]  = {cn, 6, 0x8, ct};
            s.patt[p][r + 1]  = {KEYOFF, 0, 0, 0};
            s.patt[p][r + 2]  = {FIRSTNOTE+60, 2, 0, 0}; // tok
            s.patt[p][r + 4]  = {with_snare ? uint8_t(FIRSTNOTE+48) : cn, with_snare ? uint8_t(4) : uint8_t(6), with_snare ? uint8_t(0) : uint8_t(0x8), with_snare ? uint8_t(0) : ct};
            s.patt[p][r + 6]  = {cn, 6, 0x8, ct};
            s.patt[p][r + 7]  = {KEYOFF, 0, 0, 0};
            s.patt[p][r + 8]  = {FIRSTNOTE+60, 2, 0, 0}; // tok
            s.patt[p][r + 10] = {cn, 6, 0x8, ct};
            s.patt[p][r + 11] = {KEYOFF, 0, 0, 0};
            s.patt[p][r + 12] = {with_snare ? uint8_t(FIRSTNOTE+48) : uint8_t(FIRSTNOTE+60), with_snare ? uint8_t(4) : uint8_t(2), 0, 0};
            if (build_roll && bar == 3) {
                s.patt[p][r + 13] = {FIRSTNOTE+48, 4, 0, 0};
                s.patt[p][r + 14] = {FIRSTNOTE+48, 4, 0, 0};
                s.patt[p][r + 15] = {FIRSTNOTE+48, 4, 0, 0};
            } else {
                s.patt[p][r + 14] = {FIRSTNOTE+60, 2, 0, 0};
            }
        }
        endp(p);
    };

    const uint8_t roots_main[4]   = { FIRSTNOTE+21, FIRSTNOTE+17, FIRSTNOTE+26, FIRSTNOTE+28 }; // A, F, D, E
    const uint8_t arp_main_n[4]   = { FIRSTNOTE+45, FIRSTNOTE+41, FIRSTNOTE+50, FIRSTNOTE+40 };
    const uint8_t arp_main_t[4]   = { 27, 32, 27, 37 }; // MIN7, MAJ7, MIN7, MAJ

    const uint8_t roots_bridge[4] = { FIRSTNOTE+17, FIRSTNOTE+19, FIRSTNOTE+16, FIRSTNOTE+21 }; // F, G, E, A
    const uint8_t arp_br_n[4]     = { FIRSTNOTE+41, FIRSTNOTE+43, FIRSTNOTE+40, FIRSTNOTE+45 };
    const uint8_t arp_br_t[4]     = { 32, 37, 27, 27 }; // MAJ7, MAJ, MIN7, MIN7

    // --- SECTION 1: INTRO (Patt 00, 01, 02) ---
    fill_bass(0, roots_main, false, false);
    fill_ch2_arp_drum(1, arp_main_n, arp_main_t, false, false);
    s.patt[2][0]  = {FIRSTNOTE+57, 8, 0, 0}; // A-4
    s.patt[2][8]  = {FIRSTNOTE+60, 8, 0, 0}; // C-5
    s.patt[2][16] = {FIRSTNOTE+57, 8, 0, 0}; // A-4
    s.patt[2][24] = {FIRSTNOTE+55, 8, 0, 0}; // G-4
    s.patt[2][32] = {FIRSTNOTE+53, 8, 0, 0}; // F-4
    s.patt[2][40] = {FIRSTNOTE+57, 8, 0, 0}; // A-4
    s.patt[2][48] = {FIRSTNOTE+59, 8, 0, 0}; // B-4
    s.patt[2][56] = {FIRSTNOTE+64, 8, 0, 0}; // E-5
    endp(2);

    // --- SECTION 2: VERSE / CHORUS (Patt 03, 04, 05) ---
    fill_bass(3, roots_main, true, false);
    fill_ch2_arp_drum(4, arp_main_n, arp_main_t, true, false);
    s.patt[5][0]  = {FIRSTNOTE+57, 7, 0, 0}; s.patt[5][6]  = {FIRSTNOTE+60, 7, 0, 0}; s.patt[5][10] = {FIRSTNOTE+64, 7, 0, 0}; s.patt[5][14] = {KEYOFF, 0, 0, 0};
    s.patt[5][16] = {FIRSTNOTE+62, 7, 0, 0}; s.patt[5][22] = {FIRSTNOTE+60, 7, 0, 0}; s.patt[5][26] = {FIRSTNOTE+57, 7, 0, 0}; s.patt[5][30] = {KEYOFF, 0, 0, 0};
    s.patt[5][32] = {FIRSTNOTE+53, 7, 0, 0}; s.patt[5][38] = {FIRSTNOTE+57, 7, 0, 0}; s.patt[5][42] = {FIRSTNOTE+60, 7, 0, 0}; s.patt[5][46] = {KEYOFF, 0, 0, 0};
    s.patt[5][48] = {FIRSTNOTE+59, 7, 0, 0}; s.patt[5][54] = {FIRSTNOTE+64, 7, 0, 0}; s.patt[5][58] = {FIRSTNOTE+62, 7, 0, 0}; s.patt[5][62] = {KEYOFF, 0, 0, 0};
    endp(5);

    // --- SECTION 3: REFREIN / HOOK (Patt 06, 07, 08) ---
    fill_bass(6, roots_main, true, true);
    fill_ch2_arp_drum(7, arp_main_n, arp_main_t, true, true);
    s.patt[8][0]  = {FIRSTNOTE+69, 7, 0, 0}; s.patt[8][4]  = {FIRSTNOTE+67, 7, 0, 0}; s.patt[8][6]  = {FIRSTNOTE+64, 7, 0, 0}; s.patt[8][10] = {FIRSTNOTE+60, 7, 0, 0}; s.patt[8][14] = {KEYOFF, 0, 0, 0};
    s.patt[8][16] = {FIRSTNOTE+65, 7, 0, 0}; s.patt[8][20] = {FIRSTNOTE+64, 7, 0, 0}; s.patt[8][22] = {FIRSTNOTE+60, 7, 0, 0}; s.patt[8][26] = {FIRSTNOTE+64, 7, 0, 0}; s.patt[8][30] = {KEYOFF, 0, 0, 0};
    s.patt[8][32] = {FIRSTNOTE+62, 7, 0, 0}; s.patt[8][36] = {FIRSTNOTE+65, 7, 0, 0}; s.patt[8][40] = {FIRSTNOTE+69, 7, 0, 0}; s.patt[8][44] = {FIRSTNOTE+67, 7, 0, 0}; s.patt[8][46] = {KEYOFF, 0, 0, 0};
    s.patt[8][48] = {FIRSTNOTE+68, 7, 0, 0}; s.patt[8][52] = {FIRSTNOTE+64, 7, 0, 0}; s.patt[8][56] = {FIRSTNOTE+71, 7, 0, 0}; s.patt[8][60] = {FIRSTNOTE+69, 7, 0, 0}; s.patt[8][63] = {KEYOFF, 0, 0, 0};
    endp(8);

    // --- SECTION 4: BRIDGE (Patt 09, 0A, 0B) : Fmaj7 -> G -> Em7 -> Am7 ---
    fill_bass(9, roots_bridge, false, false);
    fill_ch2_arp_drum(10, arp_br_n, arp_br_t, true, true);
    s.patt[11][0]  = {FIRSTNOTE+65, 8, 0, 0}; s.patt[11][8]  = {FIRSTNOTE+64, 8, 0, 0};
    s.patt[11][16] = {FIRSTNOTE+67, 8, 0, 0}; s.patt[11][24] = {FIRSTNOTE+62, 8, 0, 0};
    s.patt[11][32] = {FIRSTNOTE+64, 8, 0, 0}; s.patt[11][40] = {FIRSTNOTE+67, 8, 0, 0};
    s.patt[11][48] = {FIRSTNOTE+69, 7, 0, 0}; s.patt[11][62] = {KEYOFF, 0, 0, 0};
    endp(11);

    // --- SECTION 5: OUTRO / EINDE (Patt 0C, 0D, 0E) ---
    s.patt[12][0]  = {FIRSTNOTE+21, 1, 0, 0};
    s.patt[12][16] = {FIRSTNOTE+21, 5, 0, 0};
    s.patt[12][32] = {FIRSTNOTE+21, 5, 0, 0};
    s.patt[12][48] = {KEYOFF, 0, 0, 0};
    endp(12);
    s.patt[13][0]  = {FIRSTNOTE+45, 6, 0x8, 27};
    s.patt[13][1]  = {KEYOFF, 0, 0, 0};
    s.patt[13][16] = {FIRSTNOTE+45, 6, 0x8, 27};
    s.patt[13][17] = {KEYOFF, 0, 0, 0};
    s.patt[13][32] = {FIRSTNOTE+60, 2, 0, 0};
    endp(13);
    s.patt[14][0]  = {FIRSTNOTE+57, 7, 0, 0};
    s.patt[14][32] = {KEYOFF, 0, 0, 0};
    endp(14);

    // -------------------------------------------------------------------------
    // ORDERLIST: Intro -> Verse/Chorus -> Refrein -> Bridge -> Refrein -> Einde
    // -------------------------------------------------------------------------
    const uint8_t o_ch1[7] = { 0, 3, 6, 9, 6, 12, LOOPSONG };
    const uint8_t o_ch2[7] = { 1, 4, 7, 10, 7, 13, LOOPSONG };
    const uint8_t o_ch3[7] = { 2, 5, 8, 11, 8, 14, LOOPSONG };
    for (int i = 0; i < 7; ++i) {
        s.order[0][0][i] = o_ch1[i];
        s.order[0][1][i] = o_ch2[i];
        s.order[0][2][i] = o_ch3[i];
    }
    s.order[0][0][7] = 0; s.order[0][1][7] = 0; s.order[0][2][7] = 0;
    s.order_len[0][0] = 6;
    s.order_len[0][1] = 6;
    s.order_len[0][2] = 6;
}

} // namespace st64
