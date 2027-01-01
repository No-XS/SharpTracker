#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace st64 {

// Core constants matching GoatTracker 2 conventions
static constexpr int MAX_CHN            = 3;
static constexpr int MAX_PATT           = 208;
static constexpr int MAX_PATTROWS       = 128;
static constexpr int MAX_INSTR          = 64;
static constexpr int MAX_TABLES         = 4;
static constexpr int MAX_TABLELEN       = 255;
static constexpr int MAX_SONGS          = 32;
static constexpr int MAX_SONGLEN        = 254;
static constexpr int MAX_STR            = 32;
static constexpr int MAX_INSTRNAMELEN   = 16;

// Table indices (identical to GT2)
enum TableId {
    WTBL = 0,
    PTBL = 1,
    FTBL = 2,
    STBL = 3
};

// Note encoding (identical to GT2)
static constexpr uint8_t FIRSTNOTE = 0x60; // C-0
static constexpr uint8_t LASTNOTE  = 0xBC; // G#7
static constexpr uint8_t REST      = 0xBD; // ...
static constexpr uint8_t KEYOFF    = 0xBE; // ---
static constexpr uint8_t KEYON     = 0xBF; // +++
static constexpr uint8_t ENDPATT   = 0xFF; // PATT. END

// Orderlist markers (identical to GT2)
static constexpr uint8_t REPEAT    = 0xD0; // R1..RF
static constexpr uint8_t TRANSDOWN = 0xE0; // -1..-15
static constexpr uint8_t TRANSUP   = 0xF0; // +1..+15
static constexpr uint8_t LOOPSONG  = 0xFF; // RST

// Wave table command base
static constexpr uint8_t WAVECMD   = 0xF0;

// Timing constants
static constexpr double PAL_CLOCK      = 985248.0;
static constexpr double NTSC_CLOCK     = 1022727.0;
static constexpr int    PAL_FRAMERATE  = 50;
static constexpr int    NTSC_FRAMERATE = 60;
static constexpr int    PAL_RASTERLINES = 312;
static constexpr int    PAL_CYCLES_PER_LINE = 63;

// Smart Filter curve modes
enum FilterCurve : uint8_t {
    FCURVE_OFF    = 0,
    FCURVE_LINEAR = 1,
    FCURVE_EXP    = 2,
    FCURVE_SNAPPY = 3,
    FCURVE_COUNT  = 4
};

// Smart Arp chord presets
enum ArpPreset : uint8_t {
    ARP_OFF    = 0,
    ARP_MAJ    = 1, // 0, 4, 7
    ARP_MIN    = 2, // 0, 3, 7
    ARP_MAJ7   = 3, // 0, 4, 7, 11
    ARP_MIN7   = 4, // 0, 3, 7, 10
    ARP_SUS2   = 5, // 0, 2, 7
    ARP_SUS4   = 6, // 0, 5, 7
    ARP_DIM    = 7, // 0, 3, 6
    ARP_AUG    = 8, // 0, 4, 8
    ARP_PWR5   = 9, // 0, 7, 12
    ARP_OCT    = 10,// 0, 12
    ARP_CUSTOM = 11,
    ARP_COUNT  = 12
};

// Scale-lock modes
enum ScaleMode : uint8_t {
    SCALE_CHROM   = 0,
    SCALE_MAJOR   = 1,
    SCALE_MINOR   = 2,
    SCALE_DORIAN  = 3,
    SCALE_PHRYG   = 4,
    SCALE_HARMMIN = 5,
    SCALE_PENTMIN = 6,
    SCALE_PENTMAJ = 7,
    SCALE_COUNT   = 8
};

// Smart Pulse LFO shapes
enum PulseLfoShape : uint8_t {
    PW_LFO_OFF  = 0,
    PW_LFO_TRI  = 1,
    PW_LFO_SINE = 2,
    PW_LFO_SAW  = 3,
    PW_LFO_SQR  = 4,
    PW_LFO_SH   = 5, // Sample & hold
    PW_LFO_COUNT= 6
};

// Per-instrument Hard-Restart modes (C64 scene precision)
enum HardRestartMode : uint8_t {
    HR_OFF  = 0, // Legato / no reset (pads, glides)
    HR_TEST = 1, // $08 test-bit zero-phase reset + AD/SR drain
    HR_41   = 2, // Classic $41 pulse hard-restart (bypasses SID ADSR delay bug)
    HR_TAKI = 3, // Natural Beat / Taki double-snap (drain -> $41 spike -> attack)
    HR_COUNT= 4
};

// Smart modulator parameters per instrument
struct SmartInstr {
    // Hard restart / attack precision
    uint8_t hr_mode    = HR_TEST; // OFF / TEST / 41HR / TAKI
    uint8_t hr_ticks   = 1;       // 0=off/legato, 1=1-subtick crisp, 2=2-subtick classic
    uint8_t hr_ad      = 0x00;    // AD value during hard-restart
    uint8_t hr_sr      = 0x00;    // SR value during hard-restart
    uint8_t hr_wave    = 0x40;    // pre-trigger gate-OFF wave for 41HR/TAKI ($40 forces 0->1 edge!)
    uint8_t gate_len   = 0;       // TDT-style auto gate-off length in ticks (0=off, 1..255=exact ticks)
    uint8_t wtbl_mult  = 1;       // Per-instrument WTBL/drum speed: 1=1x, 2=2x (100Hz), 4=4x (200Hz)!

    // Smart Filter
    uint8_t flt_mode     = 0;     // 0=off, 1=LP, 2=BP, 3=LP+BP, 4=HP, 5=LP+HP(notch), 6=BP+HP, 7=ALL
    uint8_t flt_res      = 0;     // 0..15
    uint8_t flt_route    = 0;     // 0=off, 1=route this voice through filter
    uint8_t flt_cutoff   = 0x40;  // base 8-bit cutoff (shifted <<3 to 11-bit)
    uint8_t flt_env_amt  = 0;     // signed int8_t cast (-128..127), added to cutoff
    uint8_t flt_env_dec  = 16;    // decay speed (1..255)
    uint8_t flt_curve    = FCURVE_OFF;
    uint8_t flt_keytrack = 0;     // 0..127 (note tracking amount)

    // Smart Arp
    uint8_t arp_preset   = ARP_OFF;
    uint8_t arp_speed    = 1;     // subticks per arp step (1..15)
    uint8_t arp_swing    = 0;     // 0..7 extra subticks on odd steps
    uint8_t arp_scale    = SCALE_CHROM;
    uint8_t arp_root     = 0;     // 0=C .. 11=B
    uint8_t arp_hr       = 0;     // 1=retrigger wave/HR per arp step
    int8_t  arp_custom[4]= {0, 4, 7, 12};

    // Smart Pulse
    uint16_t pw_base     = 0x0800;// 12-bit base pulse width (0..0x0FFF)
    uint8_t  pw_lfo_shape= PW_LFO_OFF;
    uint8_t  pw_lfo_spd  = 16;    // phase increment per subtick
    uint8_t  pw_lfo_dep  = 0;     // 0..127 (scaled <<4)
    uint8_t  pw_keytrack = 0;     // 0..127
    uint8_t  pw_reset    = 1;     // 1=reset LFO phase on note trigger
};

// Classic GT2 instrument + SmartInstr extension
struct Instrument {
    uint8_t ad        = 0x09;
    uint8_t sr        = 0x00;
    uint8_t ptr[MAX_TABLES] = {0, 0, 0, 0};
    uint8_t vibdelay  = 0;
    uint8_t gatetimer = 2;     // default 2 like GT2 (high nibble = HR/flags in GT2)
    uint8_t firstwave = 0x09;
    char    name[MAX_INSTRNAMELEN + 1] = {};
    SmartInstr smart;
};

// Pattern cell (4 bytes, identical to GT2)
struct PatternRow {
    uint8_t note = REST;
    uint8_t inst = 0;
    uint8_t cmd  = 0;
    uint8_t data = 0;
};

// Complete Song Data
struct Song {
    char name[MAX_STR + 1]      = "NEW SHARPTRACKER SONG";
    char author[MAX_STR + 1]    = "ST64 USER";
    char copyright[MAX_STR + 1] = "2026 ST64";

    uint8_t    order[MAX_SONGS][MAX_CHN][MAX_SONGLEN + 2] = {};
    int        order_len[MAX_SONGS][MAX_CHN] = {};

    PatternRow patt[MAX_PATT][MAX_PATTROWS + 1];
    int        patt_len[MAX_PATT];

    Instrument instr[MAX_INSTR];

    uint8_t    ltable[MAX_TABLES][MAX_TABLELEN] = {};
    uint8_t    rtable[MAX_TABLES][MAX_TABLELEN] = {};

    // Global player settings
    uint8_t    multiplier = 1;    // 1, 2, 4, 8 (0 = 25Hz legacy)
    uint8_t    ntsc       = 0;    // 0 = PAL, 1 = NTSC
    uint8_t    sid_model  = 1;    // 0 = 6581, 1 = 8580
    uint16_t   adparam    = 0x0F00; // Default GT2 HR parameter
    uint8_t    default_tempo = 6;

    Song() {
        for (int p = 0; p < MAX_PATT; ++p) {
            patt_len[p] = 64;
            for (int r = 0; r < MAX_PATTROWS; ++r) {
                patt[p][r] = {REST, 0, 0, 0};
            }
            patt[p][64] = {ENDPATT, 0, 0, 0};
        }
        for (int s = 0; s < MAX_SONGS; ++s) {
            for (int c = 0; c < MAX_CHN; ++c) {
                order[s][c][0] = 0;
                order[s][c][1] = LOOPSONG;
                order[s][c][2] = 0;
                order_len[s][c] = 1;
            }
        }
        // Clear instrument 0 as empty
        instr[0].ad = 0;
        instr[0].sr = 0;
        instr[0].firstwave = 0;
        std::strncpy(instr[0].name, "---", MAX_INSTRNAMELEN);
    }
};

// Runtime channel state
struct ChannelState {
    uint8_t song_ptr   = 0;
    uint8_t patt_num   = 0;
    uint8_t patt_ptr   = 0; // row index
    uint8_t repeat_cnt = 0;
    int8_t  transpose  = 0;
    bool    advance    = true;
    bool    mute       = false;

    // Trigger & note
    uint8_t instr_num  = 1;
    uint8_t note       = 0x80; // current played note (FIRSTNOTE..LASTNOTE)
    uint8_t base_note  = 0x80; // note before arp/wave transpose
    uint8_t last_note  = 0x80;
    uint8_t gate       = 0xFE; // 0xFE=off, 0xFF=on
    uint8_t gatetimer  = 0;
    uint16_t note_ticks = 0;   // ticks elapsed since note trigger (for TDT-style gate_len)
    uint8_t hr_timer   = 0;    // sharp hard-restart countdown
    bool    just_triggered = false; // prevents decrementing hr_timer on the trigger tick itself
    uint8_t wave       = 0;
    uint8_t new_note   = 0;
    uint8_t next_instr = 0;
    uint8_t next_cmd   = 0;
    uint8_t next_data  = 0;

    // Frequency & modulation
    uint16_t freq      = 0;
    uint16_t target_freq = 0;
    int16_t  freq_slide = 0;
    uint16_t pulse     = 0x0800;
    int16_t  pulse_spd = 0;
    uint8_t  pulse_timer = 0;
    uint8_t  vib_timer = 0;
    uint8_t  vib_pos   = 0;
    uint8_t  vib_param = 0;
    uint8_t  cmd       = 0;
    uint8_t  cmd_data  = 0;

    // Table pointers (1-based like GT2, 0=stopped)
    uint8_t ptr[MAX_TABLES] = {0, 0, 0, 0};
    uint8_t wave_time  = 0;
    uint8_t pulse_time = 0;
    uint8_t flt_time   = 0;

    // Smart modulator runtime state
    int16_t  smart_flt_env = 0;    // 0..2048
    uint8_t  smart_arp_idx = 0;
    uint8_t  smart_arp_tmr = 0;
    uint8_t  smart_pw_phase= 0;
    int16_t  smart_pw_sh   = 0;
    uint16_t smart_lfsr    = 0xACE1;

    // Tick timing
    int8_t  tick = 0;
    uint8_t tempo = 6;
};

// Cached shadow SID registers ($D400 - $D418)
struct SidShadow {
    uint8_t regs[25] = {};
    uint8_t prev[25] = {};
    int     writes_this_tick = 0;

    void reset() {
        std::memset(regs, 0, sizeof(regs));
        std::memset(prev, 0xFF, sizeof(prev));
        regs[0x18] = 0x0F; // Master volume max
        writes_this_tick = 0;
    }
};

// Estimated 6502 performance metrics
struct PerfStats {
    int cycles_per_tick  = 0;
    int cycles_per_frame = 0;
    int rasterlines      = 0;
    int peak_rasterlines = 0;
    int sid_writes       = 0;
};

} // namespace st64
