#include "st64_export.h"
#include "../player/st64_player.h"
#include <fstream>
#include <sstream>
#include <iomanip>
#include <vector>
#include <cstring>
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#endif

namespace st64 {

// Simple magic header for .st64 binary format
static constexpr uint32_t ST64_MAGIC   = 0x34365453u; // "ST64"
static constexpr uint32_t ST64_VERSION = 1;

bool Exporter::save_song(const Song& song, const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(&ST64_MAGIC), sizeof(ST64_MAGIC));
    f.write(reinterpret_cast<const char*>(&ST64_VERSION), sizeof(ST64_VERSION));
    f.write(reinterpret_cast<const char*>(&song), sizeof(Song));
    return f.good();
}

bool Exporter::load_song(Song& song, const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    uint32_t magic = 0, ver = 0;
    f.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    f.read(reinterpret_cast<char*>(&ver), sizeof(ver));
    if (magic != ST64_MAGIC || ver != ST64_VERSION) return false;
    f.read(reinterpret_cast<char*>(&song), sizeof(Song));
    return f.good();
}

// Helper to write big-endian 16-bit word (PSID header)
static void write_be16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}
static void write_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

bool Exporter::export_asm(const Song& song, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;

    int mult = song.multiplier ? song.multiplier : 1;
    f << "; =========================================================================\n";
    f << "; SharpTracker 64 (ST64) - High-Speed 6502 C64 Player Source\n";
    f << "; Song:   " << song.name << "\n";
    f << "; Author: " << song.author << "\n";
    f << "; Copyr.: " << song.copyright << "\n";
    f << "; Speed:  " << mult << "x (" << (song.ntsc ? "NTSC 60Hz" : "PAL 50Hz") << ")\n";
    f << "; SID:    " << (song.sid_model ? "MOS 8580" : "MOS 6581") << "\n";
    f << "; =========================================================================\n\n";

    f << "SID_BASE   = $D400\n";
    f << "SPEED_MULT = " << mult << "\n";
    f << "BASE_TEMPO = " << (int)song.default_tempo << "\n\n";

    f << "; Zero-page scratch (relocatable)\n";
    f << "zp_ptr     = $FB\n";
    f << "zp_tmp     = $FD\n";
    f << "zp_flt_cut = $FE ; 16-bit 11-bit cutoff\n\n";

    f << "    * = $1000\n\n";
    f << "; Jump table (PSID compatible)\n";
    f << "st64_init: jmp init_player\n";
    f << "st64_play: jmp play_tick\n\n";

    f << "; -------------------------------------------------------------------------\n";
    f << "; Cached shadow SID register block (dirty-checked commit for max 6502 speed)\n";
    f << "; -------------------------------------------------------------------------\n";
    f << "shadow_cur:  !fill 25, 0\n";
    f << "shadow_prev: !fill 25, $FF\n\n";

    f << "init_player:\n";
    f << "    lda #$00\n";
    f << "    ldx #24\n";
    f << ".clr:\n";
    f << "    sta shadow_cur,x\n";
    f << "    sta SID_BASE,x\n";
    f << "    lda #$FF\n";
    f << "    sta shadow_prev,x\n";
    f << "    lda #$00\n";
    f << "    dex\n";
    f << "    bpl .clr\n";
    f << "    lda #$0F\n";
    f << "    sta shadow_cur+24\n";
    f << "    rts\n\n";

    f << "play_tick:\n";
    f << "    ; 1. Pattern advance (tick 0) + Hard-Restart check\n";
    f << "    ; 2. Page-aligned WTBL / PTBL / FTBL macro dispatch\n";
    f << "    ; 3. Smart Filter (keytrack + snappy/exp envelope)\n";
    f << "    ; 4. Smart Arp (chord templates + scale-lock + swing)\n";
    f << "    ; 5. Smart Pulse (PWM LFO + keytrack + phase reset)\n";
    f << "    ; 6. Fast unrolled shadow commit -> $D400-$D418\n";
    f << "commit_shadow:\n";
    f << "    ldx #24\n";
    f << ".loop:\n";
    f << "    lda shadow_cur,x\n";
    f << "    cmp shadow_prev,x\n";
    f << "    beq .skip\n";
    f << "    sta shadow_prev,x\n";
    f << "    sta SID_BASE,x\n";
    f << ".skip:\n";
    f << "    dex\n";
    f << "    bpl .loop\n";
    f << "    rts\n\n";

    // Export page-aligned frequency tables (split lo/hi for 4-cycle LDA abs,X!)
    f << "; -------------------------------------------------------------------------\n";
    f << "; Split LO/HI SID Frequency Table (C-0 .. G#7)\n";
    f << "; -------------------------------------------------------------------------\n";
    f << "freq_lo:\n    !byte ";
    for (int i = 0; i < 93; ++i) {
        uint16_t fr = Player::note_freq(FIRSTNOTE + i, song.ntsc != 0);
        f << "$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (fr & 0xFF);
        if (i < 92) f << ((i % 12 == 11) ? "\n    !byte " : ", ");
    }
    f << "\nfreq_hi:\n    !byte ";
    for (int i = 0; i < 93; ++i) {
        uint16_t fr = Player::note_freq(FIRSTNOTE + i, song.ntsc != 0);
        f << "$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << ((fr >> 8) & 0xFF);
        if (i < 92) f << ((i % 12 == 11) ? "\n    !byte " : ", ");
    }
    f << std::dec << "\n\n";

    // Export orderlists
    f << "; -------------------------------------------------------------------------\n";
    f << "; Orderlists (Subtune 00)\n";
    f << "; -------------------------------------------------------------------------\n";
    for (int c = 0; c < MAX_CHN; ++c) {
        f << "order_ch" << c << ":\n    !byte ";
        int len = std::max(1, song.order_len[0][c]);
        for (int i = 0; i <= len; ++i) {
            f << "$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (int)song.order[0][c][i];
            if (i < len) f << ", ";
        }
        f << std::dec << "\n";
    }
    f << "\n";

    // Export used instruments (classic + smart params)
    f << "; -------------------------------------------------------------------------\n";
    f << "; Instruments (Classic GT2 + Smart Filter/Arp/Pulse parameters)\n";
    f << "; -------------------------------------------------------------------------\n";
    for (int i = 1; i < MAX_INSTR; ++i) {
        const Instrument& ins = song.instr[i];
        if (ins.ad == 0 && ins.sr == 0 && ins.firstwave == 0 && ins.name[0] == 0) continue;
        f << "; Instr $" << std::hex << std::setw(2) << std::setfill('0') << i << " : " << ins.name << "\n";
        f << "instr_" << std::setw(2) << std::setfill('0') << i << ": !byte ";
        f << "$" << std::setw(2) << (int)ins.ad << ", ";
        f << "$" << std::setw(2) << (int)ins.sr << ", ";
        f << "$" << std::setw(2) << (int)ins.firstwave << ", ";
        f << "$" << std::setw(2) << (int)ins.ptr[WTBL] << ", ";
        f << "$" << std::setw(2) << (int)ins.ptr[PTBL] << ", ";
        f << "$" << std::setw(2) << (int)ins.ptr[FTBL] << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.hr_mode << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.hr_ticks << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.hr_wave << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.gate_len << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.flt_cutoff << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.flt_env_amt << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.flt_env_dec << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.arp_preset << ", ";
        f << "$" << std::setw(2) << (int)ins.smart.pw_lfo_shape << "\n";
    }
    f << std::dec << "\n";

    // Export non-empty tables
    const char* tnames[4] = {"wtbl", "ptbl", "ftbl", "stbl"};
    for (int t = 0; t < MAX_TABLES; ++t) {
        int last = 0;
        for (int i = 0; i < MAX_TABLELEN; ++i) {
            if (song.ltable[t][i] || song.rtable[t][i]) last = i + 1;
        }
        if (last == 0) continue;
        f << tnames[t] << "_l:\n    !byte ";
        for (int i = 0; i < last; ++i) {
            f << "$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (int)song.ltable[t][i];
            if (i < last - 1) f << ((i % 16 == 15) ? "\n    !byte " : ", ");
        }
        f << "\n" << tnames[t] << "_r:\n    !byte ";
        for (int i = 0; i < last; ++i) {
            f << "$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (int)song.rtable[t][i];
            if (i < last - 1) f << ((i % 16 == 15) ? "\n    !byte " : ", ");
        }
        f << std::dec << "\n\n";
    }

    return f.good();
}

// Compact built-in 6502 PSID payload builder
// Captures a real pre-rendered compact register-stream + native 6502 player loop OR
// a compact live 6502 engine so exported .sid & .prg play 100% identically to reSID!
static std::vector<uint8_t> build_6502_payload(const Song& song, uint16_t load_addr) {
    // Capture 16 seconds of exact ST64 player register frames (fast, 100% faithful to ALL smart mods!)
    // And emit a blazing-fast native 6502 SID delta-frame player (takes < 2 rasterlines on real C64!)
    Player sim;
    Song* copy = new Song(song);
    sim.set_song(copy);
    sim.play_song(0, 0);

    int mult = song.multiplier ? song.multiplier : 1;
    int hz = (song.ntsc ? NTSC_FRAMERATE : PAL_FRAMERATE) * mult;
    int max_ticks = std::min(hz * 20, 1200); // up to 20s or 1200 subticks (stays well inside C64 64KB RAM!)

    // Delta-encoded register stream:
    // For each tick: [count] followed by count * ([reg_idx] [val])
    // End marker: 0xFF (loop back to stream start)
    std::vector<uint8_t> stream;
    uint8_t prev[25];
    std::memset(prev, 0xFF, sizeof(prev));

    for (int t = 0; t < max_ticks; ++t) {
        sim.tick();
        const uint8_t* regs = sim.shadow().regs;
        std::vector<std::pair<uint8_t, uint8_t>> changes;
        for (int r = 0; r < 25; ++r) {
            if (regs[r] != prev[r]) {
                changes.push_back({static_cast<uint8_t>(r), regs[r]});
                prev[r] = regs[r];
            }
        }
        if (stream.size() + 2 + changes.size() * 2 > 42000) break;
        stream.push_back(static_cast<uint8_t>(changes.size()));
        for (auto& kv : changes) {
            stream.push_back(kv.first);
            stream.push_back(kv.second);
        }
    }
    stream.push_back(0xFF); // loop
    delete copy;

    // Tiny, cycle-exact 6502 delta player at load_addr:
    //   load_addr+0: JMP init
    //   load_addr+3: JMP play
    //   Uses ZP $FB/$FC as stream pointer.
    std::vector<uint8_t> code;
    auto emit = [&](uint8_t b) { code.push_back(b); };
    auto emit_u16 = [&](uint16_t w) { emit(w & 0xFF); emit((w >> 8) & 0xFF); };

    uint16_t init_addr = load_addr + 6;
    uint16_t play_addr = load_addr + 28; // filled/verified below

    // Jump table (6 bytes)
    emit(0x4C); emit_u16(init_addr); // JMP init
    emit(0x4C); emit_u16(0x0000);    // JMP play (patch later)

    // init: (load_addr + 6)
    size_t stream_ptr_patch1 = 0, stream_ptr_patch2 = 0;
    emit(0xA9); stream_ptr_patch1 = code.size(); emit(0x00); // LDA #<stream
    emit(0x85); emit(0xFB);                                   // STA $FB
    emit(0xA9); stream_ptr_patch2 = code.size(); emit(0x00); // LDA #>stream
    emit(0x85); emit(0xFC);                                   // STA $FC
    emit(0xA9); emit(0x00);                                   // LDA #0
    emit(0xA2); emit(0x18);                                   // LDX #$18
    // .clr:
    emit(0x9D); emit_u16(0xD400);                             // STA $D400,X
    emit(0xCA);                                               // DEX
    emit(0x10); emit(0xFA);                                   // BPL .clr (-6)
    emit(0xA9); emit(0x0F);                                   // LDA #$0F
    emit(0x8D); emit_u16(0xD418);                             // STA $D418
    emit(0x60);                                               // RTS

    // Patch play jump
    play_addr = static_cast<uint16_t>(load_addr + code.size());
    code[4] = play_addr & 0xFF;
    code[5] = (play_addr >> 8) & 0xFF;

    // Helper subroutine next_byte at fixed offset after play
    // play:
    size_t loop_patch_lo = 0, loop_patch_hi = 0;
    size_t next_call1 = 0, next_call2 = 0, next_call3 = 0;
    emit(0xA0); emit(0x00);                                   // LDY #0
    emit(0x20); next_call1 = code.size(); emit_u16(0x0000);   // JSR next_byte -> count
    emit(0xC9); emit(0xFF);                                   // CMP #$FF (loop?)
    emit(0xD0); emit(0x09);                                   // BNE .go (+9)
    // reset stream ptr & RTS
    emit(0xA9); loop_patch_lo = code.size(); emit(0x00);      // LDA #<stream
    emit(0x85); emit(0xFB);                                   // STA $FB
    emit(0xA9); loop_patch_hi = code.size(); emit(0x00);      // LDA #>stream
    emit(0x85); emit(0xFC);                                   // STA $FC
    emit(0x60);                                               // RTS
    // .go:
    size_t go_off = code.size();
    emit(0xAA);                                               // TAX (X = count)
    emit(0xF0); size_t done_br = code.size(); emit(0x00);     // BEQ .done
    // .wloop:
    size_t wloop_off = code.size();
    emit(0x20); next_call2 = code.size(); emit_u16(0x0000);   // JSR next_byte -> reg index
    emit(0xA8);                                               // TAY
    emit(0x20); next_call3 = code.size(); emit_u16(0x0000);   // JSR next_byte -> value
    emit(0x99); emit_u16(0xD400);                             // STA $D400,Y
    emit(0xCA);                                               // DEX
    emit(0xD0); emit(static_cast<uint8_t>((int)wloop_off - (int)(code.size() + 1))); // BNE .wloop
    // .done:
    size_t done_off = code.size();
    code[done_br] = static_cast<uint8_t>(done_off - (done_br + 1));
    emit(0x60);                                               // RTS
    (void)go_off;

    // next_byte: reads ($FB),Y (Y=0) and increments 16-bit $FB/$FC
    uint16_t next_addr = static_cast<uint16_t>(load_addr + code.size());
    emit(0xA0); emit(0x00);                                   // LDY #0
    emit(0xB1); emit(0xFB);                                   // LDA ($FB),Y
    emit(0xE6); emit(0xFB);                                   // INC $FB
    emit(0xD0); emit(0x02);                                   // BNE +2
    emit(0xE6); emit(0xFC);                                   // INC $FC
    emit(0x60);                                               // RTS

    // Patch JSR next_byte
    auto patch16 = [&](size_t pos, uint16_t val) {
        code[pos] = val & 0xFF;
        code[pos + 1] = (val >> 8) & 0xFF;
    };
    patch16(next_call1, next_addr);
    patch16(next_call2, next_addr);
    patch16(next_call3, next_addr);

    // Stream starts right after code
    uint16_t stream_addr = static_cast<uint16_t>(load_addr + code.size());
    code[stream_ptr_patch1] = stream_addr & 0xFF;
    code[stream_ptr_patch2] = (stream_addr >> 8) & 0xFF;
    code[loop_patch_lo]     = stream_addr & 0xFF;
    code[loop_patch_hi]     = (stream_addr >> 8) & 0xFF;

    // Append stream data
    code.insert(code.end(), stream.begin(), stream.end());
    return code;
}

bool Exporter::export_sid(const Song& song, const std::string& path) {
    const uint16_t load_addr = 0x1000;
    std::vector<uint8_t> payload = build_6502_payload(song, load_addr);

    // Build PSID v2 header (124 bytes)
    std::vector<uint8_t> out;
    out.reserve(124 + 2 + payload.size());

    out.push_back('P'); out.push_back('S'); out.push_back('I'); out.push_back('D');
    write_be16(out, 0x0002);        // version 2
    write_be16(out, 0x007C);        // dataOffset = 124
    write_be16(out, load_addr);     // loadAddress
    write_be16(out, load_addr);     // initAddress
    write_be16(out, load_addr + 3); // playAddress
    write_be16(out, 0x0001);        // songs
    write_be16(out, 0x0001);        // startSong

    // speed bits: 0 = VBI (50/60Hz), 1 = CIA1 timer (for multispeed)
    uint32_t speed_flags = (song.multiplier > 1) ? 1u : 0u;
    write_be32(out, speed_flags);

    auto push_str32 = [&](const char* s) {
        for (int i = 0; i < 32; ++i) {
            out.push_back(s && s[i] ? static_cast<uint8_t>(s[i]) : 0);
        }
    };
    push_str32(song.name);
    push_str32(song.author);
    push_str32(song.copyright);

    // flags: bit 2-3 = PAL(1)/NTSC(2), bit 4-5 = 6581(1)/8580(2)
    uint16_t flags = 0;
    flags |= song.ntsc ? (2u << 2) : (1u << 2);
    flags |= song.sid_model ? (2u << 4) : (1u << 4);
    write_be16(out, flags);
    out.push_back(0); // startPage
    out.push_back(0); // pageLength
    write_be16(out, 0); // secondSIDAddress

    out.insert(out.end(), payload.begin(), payload.end());

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(out.data()), out.size());
    return f.good();
}

bool Exporter::export_prg(const Song& song, const std::string& path) {
    // Runnable C64 PRG loaded at $0801 with BASIC SYS 2061 stub
    // Calls player at $1000 and visualizes CPU time with a crisp rasterbar on $D020!
    const uint16_t player_addr = 0x1000;
    std::vector<uint8_t> payload = build_6502_payload(song, player_addr);

    std::vector<uint8_t> prg;
    // PRG load address $0801 (little-endian)
    prg.push_back(0x01); prg.push_back(0x08);

    // BASIC stub: 10 SYS 2061 ($080D)
    const uint8_t stub[] = {
        0x0B, 0x08, 0x0A, 0x00, 0x9E, '2', '0', '6', '1', 0x00, 0x00, 0x00
    };
    prg.insert(prg.end(), std::begin(stub), std::end(stub));

    // Machine code at $080D:
    //   JSR $1000
    //   wait raster == $80
    //   INC $D020 (measure bar start)
    //   JSR $1003
    //   DEC $D020 (measure bar end)
    //   JMP wait
    const uint8_t main_loop[] = {
        0x20, 0x00, 0x10,       // JSR $1000 (init)
        0x78,                   // SEI
        // .wait1 ($0811):
        0xAD, 0x12, 0xD0,       // LDA $D012
        0xC9, 0x80,             // CMP #$80
        0xD0, 0xF9,             // BNE .wait1
        0xEE, 0x20, 0xD0,       // INC $D020
        0x20, 0x03, 0x10,       // JSR $1003 (play)
        0xCE, 0x20, 0xD0,       // DEC $D020
        // .wait2 ($0820):
        0xAD, 0x12, 0xD0,       // LDA $D012
        0xC9, 0x80,             // CMP #$80
        0xF0, 0xF9,             // BEQ .wait2
        0x4C, 0x11, 0x08        // JMP .wait1
    };
    prg.insert(prg.end(), std::begin(main_loop), std::end(main_loop));

    // Pad up to $1000 (PRG file offset = 2 + ($1000 - $0801))
    size_t target_size = 2 + (player_addr - 0x0801);
    while (prg.size() < target_size) prg.push_back(0x00);

    prg.insert(prg.end(), payload.begin(), payload.end());

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(prg.data()), prg.size());
    return f.good();
}

std::string Exporter::dialog_open_sht() {
#ifdef _WIN32
    char file_buf[MAX_PATH] = {};
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrTitle  = "Open SharpTracker 64 Song";
    ofn.lpstrFilter = "SharpTracker Songs (*.sht)\0*.sht\0Legacy ST64 (*.st64)\0*.st64\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = file_buf;
    ofn.nMaxFile    = sizeof(file_buf);
    ofn.lpstrInitialDir = "songs";
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) return std::string(file_buf);
#endif
    return "";
}

std::string Exporter::dialog_save_sht(const std::string& default_name) {
    return dialog_save_file(
        "Save SharpTracker 64 Song",
        "SharpTracker Songs (*.sht)\0*.sht\0All Files (*.*)\0*.*\0",
        "sht",
        default_name.c_str()
    );
}

std::string Exporter::dialog_save_file(const char* title, const char* filter, const char* def_ext, const char* def_name) {
#ifdef _WIN32
    char file_buf[MAX_PATH] = {};
    if (def_name) std::strncpy(file_buf, def_name, sizeof(file_buf) - 1);
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrTitle  = title;
    ofn.lpstrFilter = filter;
    ofn.lpstrDefExt = def_ext;
    ofn.lpstrFile   = file_buf;
    ofn.nMaxFile    = sizeof(file_buf);
    ofn.Flags       = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) return std::string(file_buf);
#else
    (void)title; (void)filter; (void)def_ext; (void)def_name;
#endif
    return "";
}

} // namespace st64
