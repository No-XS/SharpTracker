#include "st64_screen.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <algorithm>
#include <fstream>

namespace st64 {

Screen::Screen() {
    fb_ = new uint32_t[SCR_PIX_W * SCR_PIX_H]();
    clear(0x00);
}

Screen::~Screen() {
    shutdown();
    delete[] fb_;
    fb_ = nullptr;
}

bool Screen::load_font_and_palette() {
    // Load exact GT2 8x16 chargen.bin
    bool font_ok = false;
    const char* font_paths[] = {
        "src/ui/chargen.bin",
        "chargen.bin",
        "../src/ui/chargen.bin"
    };
    for (const char* p : font_paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) {
            f.read(reinterpret_cast<char*>(font_), sizeof(font_));
            if (f.gcount() == static_cast<std::streamsize>(sizeof(font_))) {
                font_ok = true;
                break;
            }
        }
    }

    // Default classic GT2 16-color palette (fallback)
    static const uint32_t kDefaultPal[16] = {
        0xFF000000, // 0 black
        0xFF000088, // 1 blue (GT2 status/selection)
        0xFF008800, // 2 green
        0xFF33AABB, // 3 cyan (GT2 commands)
        0xFFAA0000, // 4 red
        0xFF880088, // 5 magenta
        0xFFAA5500, // 6 brown
        0xFFBBBBBB, // 7 light gray
        0xFF555555, // 8 dark gray
        0xFF4466FF, // 9 light blue
        0xFF55FF55, // 10 light green (GT2 play highlight)
        0xFF66FFFF, // 11 light cyan (GT2 titles)
        0xFFFF5555, // 12 light red
        0xFFFF55FF, // 13 light magenta
        0xFFFFFF55, // 14 yellow (GT2 smart highlights)
        0xFFFFFFFF  // 15 white
    };
    for (int i = 0; i < 256; ++i) {
        palette_[i] = kDefaultPal[i & 15];
    }

    // Try loading exact palette.bin (overrides first 16 entries)
    const char* pal_paths[] = {
        "src/ui/palette.bin",
        "palette.bin",
        "../src/ui/palette.bin"
    };
    for (const char* p : pal_paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) {
            uint8_t raw[768] = {};
            f.read(reinterpret_cast<char*>(raw), sizeof(raw));
            if (f.gcount() >= 48) {
                uint8_t maxv = 0;
                for (int i = 0; i < 48; ++i) maxv = std::max(maxv, raw[i]);
                int shift = (maxv <= 63) ? 2 : 0;
                for (int i = 0; i < 16; ++i) {
                    uint8_t r = static_cast<uint8_t>(std::min(255, raw[i * 3 + 0] << shift));
                    uint8_t g = static_cast<uint8_t>(std::min(255, raw[i * 3 + 1] << shift));
                    uint8_t b = static_cast<uint8_t>(std::min(255, raw[i * 3 + 2] << shift));
                    palette_[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
                }
                break;
            }
        }
    }

    return font_ok;
}

bool Screen::init(const char* title, int scale) {
    scale_ = std::clamp(scale, 1, 3);
    if (!load_font_and_palette()) {
        std::fprintf(stderr, "Warning: chargen.bin not found in src/ui/\n");
    }

    // Pick a crisp window size that always fits inside the usable desktop area (so titlebar & close button are always visible!)
    int win_w = SCR_PIX_W * scale_;
    int win_h = SCR_PIX_H * scale_;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
        int max_w = usable.w - 40;
        int max_h = usable.h - 60; // room for title bar
        if (win_w > max_w || win_h > max_h) {
            float sx = static_cast<float>(max_w) / static_cast<float>(SCR_PIX_W);
            float sy = static_cast<float>(max_h) / static_cast<float>(SCR_PIX_H);
            float s = std::max(1.0f, std::min(sx, sy));
            win_w = static_cast<int>(SCR_PIX_W * s);
            win_h = static_cast<int>(SCR_PIX_H * s);
        }
    }

    window_ = SDL_CreateWindow(
        title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        win_w, win_h,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!window_) return false;

    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer_) {
        renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer_) return false;

    SDL_RenderSetLogicalSize(renderer_, SCR_PIX_W, SCR_PIX_H);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // crisp pixel scaling!

    texture_ = SDL_CreateTexture(
        renderer_,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        SCR_PIX_W, SCR_PIX_H
    );
    if (!texture_) return false;

    clear(0x00);
    return true;
}

void Screen::shutdown() {
    if (texture_)  { SDL_DestroyTexture(texture_);  texture_ = nullptr; }
    if (renderer_) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
    if (window_)   { SDL_DestroyWindow(window_);    window_ = nullptr; }
}

void Screen::clear(uint8_t color) {
    std::memset(chars_, ' ', sizeof(chars_));
    std::memset(colors_, color, sizeof(colors_));
}

void Screen::printblankc(int x, int y, uint8_t color, int len) {
    if (y < 0 || y >= SCR_ROWS) return;
    for (int i = 0; i < len; ++i) {
        int cx = x + i;
        if (cx >= 0 && cx < SCR_COLS) {
            chars_[y][cx] = ' ';
            colors_[y][cx] = color;
        }
    }
}

void Screen::printchar(int x, int y, uint8_t color, uint8_t ch) {
    if (x < 0 || x >= SCR_COLS || y < 0 || y >= SCR_ROWS) return;
    chars_[y][x] = ch;
    colors_[y][x] = color;
}

void Screen::printtext(int x, int y, uint8_t color, const char* text) {
    if (!text || y < 0 || y >= SCR_ROWS) return;
    int cx = x;
    while (*text && cx < SCR_COLS) {
        if (cx >= 0) {
            chars_[y][cx] = static_cast<uint8_t>(*text);
            colors_[y][cx] = color;
        }
        ++text;
        ++cx;
    }
}

void Screen::printf(int x, int y, uint8_t color, const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    printtext(x, y, color, buf);
}

void Screen::printbg(int x, int y, uint8_t bg_color, int len) {
    if (y < 0 || y >= SCR_ROWS) return;
    uint8_t bg = static_cast<uint8_t>((bg_color & 0x0F) << 4);
    for (int i = 0; i < len; ++i) {
        int cx = x + i;
        if (cx >= 0 && cx < SCR_COLS) {
            colors_[y][cx] = static_cast<uint8_t>((colors_[y][cx] & 0x0F) | bg);
        }
    }
}

void Screen::draw_hline(int x, int y, int len, uint8_t color, uint8_t ch) {
    for (int i = 0; i < len; ++i) printchar(x + i, y, color, ch);
}

void Screen::draw_box(int x, int y, int w, int h, uint8_t color) {
    if (w < 2 || h < 2) return;
    for (int i = 1; i < w - 1; ++i) {
        printchar(x + i, y, color, '-');
        printchar(x + i, y + h - 1, color, '-');
    }
    for (int j = 1; j < h - 1; ++j) {
        printchar(x, y + j, color, '|');
        printchar(x + w - 1, y + j, color, '|');
    }
    printchar(x, y, color, '+');
    printchar(x + w - 1, y, color, '+');
    printchar(x, y + h - 1, color, '+');
    printchar(x + w - 1, y + h - 1, color, '+');
}

void Screen::render_chars_to_fb() {
    for (int cy = 0; cy < SCR_ROWS; ++cy) {
        for (int cx = 0; cx < SCR_COLS; ++cx) {
            uint8_t ch = chars_[cy][cx];
            uint8_t col = colors_[cy][cx];
            uint32_t fg = palette_[col & 0x0F];
            uint32_t bg = palette_[(col >> 4) & 0x0F];
            const uint8_t* glyph = &font_[ch * CHAR_H];

            int base_y = cy * CHAR_H;
            int base_x = cx * CHAR_W;
            for (int row = 0; row < CHAR_H; ++row) {
                uint8_t bits = glyph[row];
                uint32_t* dst = &fb_[(base_y + row) * SCR_PIX_W + base_x];
                dst[0] = (bits & 0x80) ? fg : bg;
                dst[1] = (bits & 0x40) ? fg : bg;
                dst[2] = (bits & 0x20) ? fg : bg;
                dst[3] = (bits & 0x10) ? fg : bg;
                dst[4] = (bits & 0x08) ? fg : bg;
                dst[5] = (bits & 0x04) ? fg : bg;
                dst[6] = (bits & 0x02) ? fg : bg;
                dst[7] = (bits & 0x01) ? fg : bg;
            }
        }
    }
}

void Screen::draw_scope(int px, int py, int pw, int ph, const int16_t* samples, int count, uint32_t fg, uint32_t bg) {
    if (pw <= 0 || ph <= 0 || !samples || count <= 0) return;
    // Clear box
    for (int y = 0; y < ph; ++y) {
        int dy = py + y;
        if (dy < 0 || dy >= SCR_PIX_H) continue;
        for (int x = 0; x < pw; ++x) {
            int dx = px + x;
            if (dx >= 0 && dx < SCR_PIX_W) fb_[dy * SCR_PIX_W + dx] = bg;
        }
    }
    int prev_y = py + ph / 2;
    for (int x = 0; x < pw; ++x) {
        int idx = (x * count) / pw;
        int val = samples[idx];
        int y = py + (ph / 2) - (val * (ph / 2 - 2)) / 32768;
        y = std::clamp(y, py, py + ph - 1);
        int y0 = std::min(prev_y, y);
        int y1 = std::max(prev_y, y);
        int dx = px + x;
        if (dx >= 0 && dx < SCR_PIX_W) {
            for (int yy = y0; yy <= y1; ++yy) {
                fb_[yy * SCR_PIX_W + dx] = fg;
            }
        }
        prev_y = y;
    }
}

void Screen::present() {
    render_chars_to_fb();
    SDL_UpdateTexture(texture_, nullptr, fb_, SCR_PIX_W * sizeof(uint32_t));
    SDL_RenderClear(renderer_);
    SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
    SDL_RenderPresent(renderer_);
}

void Screen::toggle_fullscreen() {
    if (!window_) return;
    fullscreen_ = !fullscreen_;
    SDL_SetWindowFullscreen(window_, fullscreen_ ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void Screen::set_scale(int scale) {
    scale_ = std::clamp(scale, 1, 3);
    if (window_ && !fullscreen_) {
        SDL_SetWindowSize(window_, SCR_PIX_W * scale_, SCR_PIX_H * scale_);
        SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
}

bool Screen::window_to_cell(int wx, int wy, int& cx, int& cy) const {
    if (!window_) return false;
    // SDL2-compat (SDL3) with SDL_RenderSetLogicalSize already delivers event coords in logical pixels (800x592)!
    cx = wx / CHAR_W;
    cy = wy / CHAR_H;
    return (cx >= 0 && cx < SCR_COLS && cy >= 0 && cy < SCR_ROWS);
}

} // namespace st64
