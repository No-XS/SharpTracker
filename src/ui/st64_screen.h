#pragma once
#include <SDL2/SDL.h>
#include <cstdint>
#include <string>

namespace st64 {

// Exact GoatTracker 2 screen dimensions (100x37 chars, 8x16 bitmap font)
static constexpr int SCR_COLS   = 100;
static constexpr int SCR_ROWS   = 37;
static constexpr int CHAR_W     = 8;
static constexpr int CHAR_H     = 16;
static constexpr int SCR_PIX_W  = SCR_COLS * CHAR_W; // 800
static constexpr int SCR_PIX_H  = SCR_ROWS * CHAR_H; // 592

// Exact GoatTracker 2 color scheme indices
enum GTColor : uint8_t {
    C_BLACK   = 0,
    C_BLUE    = 1,
    C_GREEN   = 2,
    C_CYAN    = 3,
    C_RED     = 4,
    C_MAGENTA = 5,
    C_BROWN   = 6,
    C_LGRAY   = 7,
    C_DGRAY   = 8,
    C_LBLUE   = 9,
    C_LGREEN  = 10,
    C_LCYAN   = 11,
    C_LRED    = 12,
    C_LMAGENTA= 13,
    C_YELLOW  = 14,
    C_WHITE   = 15,

    // Semantic GT2 aliases (fg + bg*16)
    CNORMAL   = 0x07, // light gray on black
    CMUTE     = 0x08, // dark gray on black
    CEDIT     = 0x0F, // white on black
    CPLAYING  = 0x0A, // light green on black
    CCOMMAND  = 0x03, // cyan on black
    CTITLE    = 0x0B, // light cyan on black
    CSTATUS   = 0x1F, // white on blue
    CALERT    = 0x0C, // light red on black
    CSMART    = 0x0E, // yellow on black
};

class Screen {
public:
    Screen();
    ~Screen();

    bool init(const char* title, int scale = 2);
    void shutdown();

    void clear(uint8_t color = 0x00);
    void printblankc(int x, int y, uint8_t color, int len);
    void printchar(int x, int y, uint8_t color, uint8_t ch);
    void printtext(int x, int y, uint8_t color, const char* text);
    void printf(int x, int y, uint8_t color, const char* fmt, ...);
    void printbg(int x, int y, uint8_t bg_color, int len);
    void draw_hline(int x, int y, int len, uint8_t color, uint8_t ch = 0xC4);
    void draw_box(int x, int y, int w, int h, uint8_t color);

    // Optional mini oscilloscope directly into framebuffer pixels
    void draw_scope(int px, int py, int pw, int ph, const int16_t* samples, int count, uint32_t fg, uint32_t bg);

    void present();
    void toggle_fullscreen();
    void set_scale(int scale);
    int  scale() const { return scale_; }

    // Convert mouse pixel coordinates to character cell
    bool window_to_cell(int wx, int wy, int& cx, int& cy) const;

private:
    bool load_font_and_palette();
    void render_chars_to_fb();

    SDL_Window*   window_   = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture*  texture_  = nullptr;

    uint8_t  chars_[SCR_ROWS][SCR_COLS]  = {};
    uint8_t  colors_[SCR_ROWS][SCR_COLS] = {};

    uint8_t  font_[256 * CHAR_H] = {};
    uint32_t palette_[256]       = {};
    uint32_t* fb_                = nullptr;

    int  scale_ = 2;
    bool fullscreen_ = false;
};

} // namespace st64
