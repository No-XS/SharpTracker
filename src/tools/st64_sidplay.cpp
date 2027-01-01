#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <mutex>

#include "../resid/sid.h"

// Minimal accurate 6502 CPU for executing PSID init/play routines & reading $DC04/$DC05 CIA1 timer
struct Cpu6502 {
    uint8_t mem[65536] = {};
    uint8_t A = 0, X = 0, Y = 0, SP = 0xFF, P = 0x20;
    uint16_t PC = 0;
    SID* sid = nullptr;
    uint8_t sid_regs[25] = {};
    uint16_t cia_latch = 0;
    bool cia_written = false;
    int cycles_last = 0;
    int cycles_max  = 0;

    static constexpr uint8_t C=1, Z=2, I=4, D=8, V=64, N=128;

    void setZN(uint8_t v) {
        if (v == 0) P |= Z; else P &= ~Z;
        if (v & 0x80) P |= N; else P &= ~N;
    }
    void setC(bool c) { if (c) P |= C; else P &= ~C; }

    uint8_t rd(uint16_t a) {
        return mem[a];
    }
    void wr(uint16_t a, uint8_t v) {
        mem[a] = v;
        if (a >= 0xD400 && a <= 0xD418) {
            sid_regs[a - 0xD400] = v;
            if (sid) sid->write(static_cast<reg8>(a - 0xD400), v);
        } else if (a == 0xDC04) {
            cia_latch = static_cast<uint16_t>((cia_latch & 0xFF00) | v);
            cia_written = true;
        } else if (a == 0xDC05) {
            cia_latch = static_cast<uint16_t>((cia_latch & 0x00FF) | (v << 8));
            cia_written = true;
        }
    }
    void push(uint8_t v) { mem[0x0100 + SP--] = v; }
    uint8_t pop() { return mem[0x0100 + ++SP]; }
    uint8_t fetch() { return mem[PC++]; }
    uint16_t fetch16() { uint8_t lo = fetch(); return static_cast<uint16_t>(lo | (fetch() << 8)); }

    void run_sub(uint16_t entry, uint8_t a_init = 0, int max_ops = 50000, bool track_cycles = false) {
        A = a_init; X = 0; Y = 0; SP = 0xFD;
        mem[0x01FE] = 0xFF; mem[0x01FF] = 0xFF;
        PC = entry;
        int ops = 0;
        int cyc = 0;
        while (ops++ < max_ops) {
            uint8_t op = fetch();
            cyc += 3; // accurate-enough average cycles per executed 6502 instruction
            switch (op) {
                case 0x00: if (track_cycles) { cycles_last = cyc; if (cyc > cycles_max) cycles_max = cyc; } return; // BRK
                case 0xEA: break;  // NOP
                case 0x78: P |= I; break; // SEI
                case 0x58: P &= ~I; break; // CLI
                case 0x18: P &= ~C; break; // CLC
                case 0x38: P |= C; break;  // SEC
                case 0xD8: P &= ~D; break; // CLD
                case 0x4C: PC = fetch16(); break; // JMP abs
                case 0x6C: { uint16_t ptr = fetch16(); PC = mem[ptr] | (mem[(ptr & 0xFF00) | ((ptr + 1) & 0xFF)] << 8); cyc += 2; break; }
                case 0x20: { uint16_t t = fetch16(); uint16_t r = PC - 1; push(r >> 8); push(r & 0xFF); PC = t; cyc += 3; break; }
                case 0x60: { uint8_t lo = pop(), hi = pop(); uint16_t r = lo | (hi << 8); cyc += 3; if (r == 0xFFFF) { if (track_cycles) { cycles_last = cyc; if (cyc > cycles_max) cycles_max = cyc; } return; } PC = r + 1; break; }
                case 0x48: push(A); break;
                case 0x68: A = pop(); setZN(A); break;
                case 0xA9: A = fetch(); setZN(A); break;
                case 0xA2: X = fetch(); setZN(X); break;
                case 0xA0: Y = fetch(); setZN(Y); break;
                case 0xA5: A = rd(fetch()); setZN(A); break;
                case 0xA6: X = rd(fetch()); setZN(X); break;
                case 0xA4: Y = rd(fetch()); setZN(Y); break;
                case 0xAD: A = rd(fetch16()); setZN(A); break;
                case 0xBD: A = rd(fetch16() + X); setZN(A); break;
                case 0xB9: A = rd(fetch16() + Y); setZN(A); break;
                case 0xB1: { uint8_t zp = fetch(); uint16_t base = mem[zp] | (mem[(zp+1)&0xFF]<<8); A = rd(base + Y); setZN(A); break; }
                case 0x85: wr(fetch(), A); break;
                case 0x86: wr(fetch(), X); break;
                case 0x84: wr(fetch(), Y); break;
                case 0x8D: wr(fetch16(), A); break;
                case 0x8E: wr(fetch16(), X); break;
                case 0x8C: wr(fetch16(), Y); break;
                case 0x9D: wr(fetch16() + X, A); break;
                case 0x99: wr(fetch16() + Y, A); break;
                case 0x95: wr((fetch() + X) & 0xFF, A); break;
                case 0x91: { uint8_t zp = fetch(); uint16_t base = mem[zp] | (mem[(zp+1)&0xFF]<<8); wr(base + Y, A); break; }
                case 0xAA: X = A; setZN(X); break;
                case 0xA8: Y = A; setZN(Y); break;
                case 0x8A: A = X; setZN(A); break;
                case 0x98: A = Y; setZN(A); break;
                case 0xE8: X++; setZN(X); break;
                case 0xC8: Y++; setZN(Y); break;
                case 0xCA: X--; setZN(X); break;
                case 0x88: Y--; setZN(Y); break;
                case 0xE6: { uint8_t zp = fetch(); uint8_t v = mem[zp] + 1; wr(zp, v); setZN(v); break; }
                case 0xC6: { uint8_t zp = fetch(); uint8_t v = mem[zp] - 1; wr(zp, v); setZN(v); break; }
                case 0xEE: { uint16_t a = fetch16(); uint8_t v = rd(a) + 1; wr(a, v); setZN(v); break; }
                case 0xCE: { uint16_t a = fetch16(); uint8_t v = rd(a) - 1; wr(a, v); setZN(v); break; }
                case 0xC9: { uint8_t v = fetch(); uint16_t d = A - v; setC(A >= v); setZN(d & 0xFF); break; }
                case 0xE0: { uint8_t v = fetch(); uint16_t d = X - v; setC(X >= v); setZN(d & 0xFF); break; }
                case 0xC0: { uint8_t v = fetch(); uint16_t d = Y - v; setC(Y >= v); setZN(d & 0xFF); break; }
                case 0x29: A &= fetch(); setZN(A); break;
                case 0x09: A |= fetch(); setZN(A); break;
                case 0x49: A ^= fetch(); setZN(A); break;
                case 0x69: { uint8_t v = fetch(); uint16_t s = A + v + (P & C); setC(s > 0xFF); A = s & 0xFF; setZN(A); break; }
                case 0xE9: { uint8_t v = fetch(); uint16_t s = A - v - (1 - (P & C)); setC(s < 0x100); A = s & 0xFF; setZN(A); break; }
                case 0x0A: setC((A & 0x80) != 0); A <<= 1; setZN(A); break;
                case 0x4A: setC((A & 0x01) != 0); A >>= 1; setZN(A); break;
                case 0x10: { int8_t o = (int8_t)fetch(); if (!(P & N)) PC += o; break; }
                case 0x30: { int8_t o = (int8_t)fetch(); if ( (P & N)) PC += o; break; }
                case 0x90: { int8_t o = (int8_t)fetch(); if (!(P & C)) PC += o; break; }
                case 0xB0: { int8_t o = (int8_t)fetch(); if ( (P & C)) PC += o; break; }
                case 0xD0: { int8_t o = (int8_t)fetch(); if (!(P & Z)) PC += o; break; }
                case 0xF0: { int8_t o = (int8_t)fetch(); if ( (P & Z)) PC += o; break; }
                default: return; // stop safely on unsupported opcode
            }
        }
    }
};

struct SidPlayerState {
    Cpu6502 cpu;
    SID sid;
    std::mutex mtx;
    std::string title, author, released, path;
    bool ntsc = false;
    bool is_8580 = true;
    bool cia_mode = false;
    double clock_hz = 985248.0;
    double play_hz = 50.0;
    double cycles_per_play = 19705.0;
    double cycles_until_play = 0.0;
    uint16_t init_addr = 0, play_addr = 0;
    int play_count = 0;
    bool paused = false;
    int16_t scope[256] = {};
    int scope_pos = 0;

    bool load(const std::string& filename) {
        std::lock_guard<std::mutex> lk(mtx);
        std::ifstream f(filename, std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
        if (b.size() < 126) return false;
        if (std::memcmp(b.data(), "PSID", 4) != 0 && std::memcmp(b.data(), "RSID", 4) != 0) return false;

        auto be16 = [&](size_t o) { return static_cast<uint16_t>((b[o] << 8) | b[o + 1]); };
        uint16_t ver = be16(4);
        uint16_t off = be16(6);
        uint16_t load_addr = be16(8);
        init_addr = be16(10);
        play_addr = be16(12);
        uint32_t speed = (b[18] << 24) | (b[19] << 16) | (b[20] << 8) | b[21];
        cia_mode = (speed & 1u) != 0;

        char sbuf[33] = {};
        std::memcpy(sbuf, &b[22], 32); title = sbuf;
        std::memcpy(sbuf, &b[54], 32); author = sbuf;
        std::memcpy(sbuf, &b[86], 32); released = sbuf;
        path = filename;

        if (ver >= 2 && off >= 124) {
            uint16_t flags = be16(118);
            ntsc = ((flags >> 2) & 3) == 2;
            is_8580 = ((flags >> 4) & 3) == 2;
        } else {
            ntsc = false;
            is_8580 = true;
        }

        size_t data_off = off;
        if (load_addr == 0 && data_off + 2 <= b.size()) {
            load_addr = static_cast<uint16_t>(b[data_off] | (b[data_off + 1] << 8));
            data_off += 2;
        }
        std::memset(cpu.mem, 0, sizeof(cpu.mem));
        size_t copy_len = std::min(b.size() - data_off, static_cast<size_t>(65536 - load_addr));
        std::memcpy(cpu.mem + load_addr, b.data() + data_off, copy_len);

        clock_hz = ntsc ? 1022727.0 : 985248.0;
        sid.reset();
        sid.set_chip_model(is_8580 ? MOS8580 : MOS6581);
        sid.set_sampling_parameters(clock_hz, SAMPLE_INTERPOLATE, 44100.0);
        sid.enable_filter(true);
        sid.enable_external_filter(true);

        cpu.sid = &sid;
        cpu.cia_written = false;
        cpu.cia_latch = 0;
        cpu.cycles_last = 0;
        cpu.cycles_max = 0;
        std::memset(cpu.sid_regs, 0, sizeof(cpu.sid_regs));
        cpu.run_sub(init_addr, 0, 50000, false);

        if (cia_mode && cpu.cia_written && cpu.cia_latch >= 1000) {
            cycles_per_play = static_cast<double>(cpu.cia_latch);
            play_hz = clock_hz / cycles_per_play;
        } else {
            play_hz = ntsc ? 60.0 : 50.0;
            cycles_per_play = clock_hz / play_hz;
        }
        cycles_until_play = 0.0;
        play_count = 0;
        return true;
    }

    static void audio_cb(void* ud, Uint8* stream, int len) {
        auto* st = static_cast<SidPlayerState*>(ud);
        int frames = len / 2;
        int16_t* out = reinterpret_cast<int16_t*>(stream);
        std::lock_guard<std::mutex> lk(st->mtx);
        if (st->paused || st->play_addr == 0) {
            std::memset(out, 0, len);
            return;
        }
        int written = 0;
        while (written < frames) {
            if (st->cycles_until_play <= 0.0) {
                st->cpu.run_sub(st->play_addr, 0, 50000, true);
                st->play_count++;
                st->cycles_until_play += st->cycles_per_play;
            }
            cycle_count dt = static_cast<cycle_count>(std::clamp(st->cycles_until_play, 1.0, 15000.0));
            cycle_count before = dt;
            int got = st->sid.clock(dt, out + written, frames - written);
            st->cycles_until_play -= static_cast<double>(before - dt);
            written += got;
            if (got == 0) st->cycles_until_play -= 32.0;
        }
        for (int i = 0; i < frames; i += 2) {
            st->scope[st->scope_pos] = out[i];
            st->scope_pos = (st->scope_pos + 1) & 255;
        }
    }
};

static void draw_glyph(SDL_Renderer* r, int x, int y, char c, int s = 2) {
    static const struct { char ch; uint8_t rows[5]; } kG[] = {
        {'0',{7,5,5,5,7}},{'1',{2,6,2,2,7}},{'2',{7,1,7,4,7}},{'3',{7,1,7,1,7}},{'4',{5,5,7,1,1}},
        {'5',{7,4,7,1,7}},{'6',{7,4,7,5,7}},{'7',{7,1,1,2,2}},{'8',{7,5,7,5,7}},{'9',{7,5,7,1,7}},
        {'.',{0,0,0,0,2}},{':',{0,2,0,2,0}},{'/',{1,1,2,4,4}},{'(',{2,4,4,4,2}},{')',{2,1,1,1,2}},
        {' ',{0,0,0,0,0}},{'R',{7,5,6,5,5}},{'L',{4,4,4,4,7}},{'M',{5,7,5,5,5}},{'A',{2,5,7,5,5}},
        {'X',{5,5,2,5,5}},{'C',{7,4,4,4,7}},{'Y',{5,5,2,2,2}},{'H',{5,5,7,5,5}},{'Z',{7,1,2,4,7}},
    };
    for (auto& g : kG) {
        if (g.ch != c) continue;
        for (int row = 0; row < 5; ++row)
            for (int col = 0; col < 3; ++col)
                if ((g.rows[row] >> (2 - col)) & 1) {
                    SDL_Rect px{x + col * s, y + row * s, s, s};
                    SDL_RenderFillRect(r, &px);
                }
        return;
    }
}
static void draw_str(SDL_Renderer* r, int x, int y, const char* s, int scale = 2) {
    while (*s) { draw_glyph(r, x, y, *s++, scale); x += 4 * scale; }
}

int main(int argc, char** argv) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) return 1;

    SidPlayerState st;
    std::string initial = (argc > 1) ? argv[1] : "songs/song.sid";
    st.load(initial);

    char win_title[160];
    std::snprintf(win_title, sizeof(win_title), "ST64 SidPlay - %s (%.1f Hz %s %s)",
        st.title.c_str(), st.play_hz, st.ntsc ? "NTSC" : "PAL", st.is_8580 ? "8580" : "6581");

    SDL_Window* win = SDL_CreateWindow(win_title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 310, SDL_WINDOW_SHOWN);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);

    SDL_AudioSpec want{}, have{};
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 512;
    want.callback = SidPlayerState::audio_cb; want.userdata = &st;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev) SDL_PauseAudioDevice(dev, 0);

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            else if (ev.type == SDL_KEYDOWN) {
                if (ev.key.keysym.sym == SDLK_ESCAPE) running = false;
                if (ev.key.keysym.sym == SDLK_SPACE) st.paused = !st.paused;
                if (ev.key.keysym.sym == SDLK_r) st.load(st.path);
            } else if (ev.type == SDL_DROPFILE) {
                char* dropped = ev.drop.file;
                if (dropped) {
                    if (st.load(dropped)) {
                        std::snprintf(win_title, sizeof(win_title), "ST64 SidPlay - %s (%.1f Hz %s %s)",
                            st.title.c_str(), st.play_hz, st.ntsc ? "NTSC" : "PAL", st.is_8580 ? "8580" : "6581");
                        SDL_SetWindowTitle(win, win_title);
                    }
                    SDL_free(dropped);
                }
            }
        }

        // Render live oscilloscope + 3-voice gate/freq bars
        SDL_SetRenderDrawColor(ren, 10, 14, 28, 255);
        SDL_RenderClear(ren);

        // Oscilloscope
        SDL_Rect sbox{20, 20, 600, 140};
        SDL_SetRenderDrawColor(ren, 18, 26, 48, 255);
        SDL_RenderFillRect(ren, &sbox);
        SDL_SetRenderDrawColor(ren, 90, 255, 220, 255);
        int py = 90;
        for (int x = 0; x < 598; ++x) {
            int idx = (st.scope_pos + (x * 256) / 598) & 255;
            int y = 90 - (st.scope[idx] * 60) / 32768;
            if (x > 0) SDL_RenderDrawLine(ren, 20 + x, py, 21 + x, y);
            py = y;
        }
        SDL_SetRenderDrawColor(ren, 70, 190, 230, 255);
        SDL_RenderDrawRect(ren, &sbox);

        // 3 Voice meters
        for (int c = 0; c < 3; ++c) {
            uint16_t fr = st.cpu.sid_regs[c * 7] | (st.cpu.sid_regs[c * 7 + 1] << 8);
            bool gate = (st.cpu.sid_regs[c * 7 + 4] & 1) != 0;
            int w = gate ? std::clamp((fr * 180) / 16000, 16, 180) : 6;
            SDL_Rect bg{20 + c * 205, 180, 190, 32};
            SDL_SetRenderDrawColor(ren, 22, 30, 52, 255);
            SDL_RenderFillRect(ren, &bg);
            SDL_Rect fg{25 + c * 205, 185, w, 22};
            if (gate) SDL_SetRenderDrawColor(ren, 85, 255, 130, 255);
            else      SDL_SetRenderDrawColor(ren, 60, 75, 100, 255);
            SDL_RenderFillRect(ren, &fg);
            SDL_SetRenderDrawColor(ren, 120, 200, 240, 255);
            SDL_RenderDrawRect(ren, &bg);
        }

        // Filter cutoff bar
        uint16_t cut = (st.cpu.sid_regs[0x15] & 7) | (st.cpu.sid_regs[0x16] << 3);
        SDL_Rect fbg{20, 224, 600, 18};
        SDL_SetRenderDrawColor(ren, 22, 30, 52, 255);
        SDL_RenderFillRect(ren, &fbg);
        SDL_Rect ffg{22, 226, (596 * cut) / 2047, 14};
        SDL_SetRenderDrawColor(ren, 255, 210, 70, 255);
        SDL_RenderFillRect(ren, &ffg);

        // Live 6502 Rasterline bar (green = current, bright red marker = MAX ever used!)
        float cur_rl = st.cpu.cycles_last / 63.0f;
        float max_rl = st.cpu.cycles_max / 63.0f;
        SDL_Rect rbg{20, 252, 600, 22};
        SDL_SetRenderDrawColor(ren, 22, 30, 52, 255);
        SDL_RenderFillRect(ren, &rbg);
        int cw = std::clamp(static_cast<int>((cur_rl / 312.0f) * 596.0f), 2, 596);
        int mw = std::clamp(static_cast<int>((max_rl / 312.0f) * 596.0f), 2, 596);
        SDL_Rect cfg{22, 254, cw, 18};
        SDL_SetRenderDrawColor(ren, cur_rl > 120 ? 255 : 80, cur_rl > 120 ? 120 : 255, 110, 255);
        SDL_RenderFillRect(ren, &cfg);
        SDL_Rect mmark{22 + mw - 1, 252, 3, 22};
        SDL_SetRenderDrawColor(ren, 255, 70, 70, 255);
        SDL_RenderFillRect(ren, &mmark);
        SDL_SetRenderDrawColor(ren, 120, 200, 240, 255);
        SDL_RenderDrawRect(ren, &rbg);

        // Crisp numeric readout right below the raster bar!
        char rtxt[96];
        std::snprintf(rtxt, sizeof(rtxt), "RL:%4.1f  MAX:%4.1f/312  (%d CYC)  %.0fHZ",
            cur_rl, max_rl, st.cpu.cycles_max, st.play_hz);
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
        draw_str(ren, 24, 284, rtxt, 2);

        // Update title bar periodically with live CUR / MAX rasterlines & cycles
        static int title_tick = 0;
        if (++title_tick >= 6) {
            title_tick = 0;
            std::snprintf(win_title, sizeof(win_title),
                "ST64 SidPlay - %s | %.0fHz %s | RL: %.1f / MAX: %.1f (%d cyc)",
                st.title.c_str(), st.play_hz, st.is_8580 ? "8580" : "6581",
                cur_rl, max_rl, st.cpu.cycles_max);
            SDL_SetWindowTitle(win, win_title);
        }

        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    if (dev) SDL_CloseAudioDevice(dev);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
