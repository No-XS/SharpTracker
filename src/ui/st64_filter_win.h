#pragma once
#include <SDL2/SDL.h>
#include <vector>
#include "../player/st64_types.h"
#include "../player/st64_player.h"

namespace st64 {

struct FilterNode {
    float   t;        // normalized time 0.0 .. 1.0
    float   val;      // normalized cutoff 0.0 .. 1.0 (0..2047)
    uint8_t mode = 1; // per-segment SID filter mode (0=OFF,1=LP,2=BP,3=LP+BP,4=HP,5=NOTCH,6=BP+HP,7=ALL)
};

class FilterWindow {
public:
    FilterWindow();
    ~FilterWindow();

    void open(int ftbl_start_row);
    void close();
    bool is_open() const { return window_ != nullptr; }
    int  start_row() const { return start_row_; }
    Uint32 window_id() const { return win_id_; }

    void handle_event(const SDL_Event& ev, Song& song, Player& player);
    void render(const Song& song, const Player& player);

private:
    void init_default_nodes();
    void load_nodes_from_ftbl(const Song& song);
    void apply_nodes_to_ftbl(Song& song);
    int  find_node_at(int mx, int my) const;
    float y_to_val(int my, int ty, int th) const;
    int   val_to_y(float val, int ty, int th) const;
    float x_to_t(int mx, int tx, int tw) const;
    int   t_to_x(float t, int tx, int tw) const;
    float x_to_freq(int mx, int gx, int gw) const;
    int   freq_to_x(float f, int gx, int gw) const;

    SDL_Window*   window_   = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    Uint32        win_id_   = 0;
    int           start_row_= 0; // 0-based FTBL index

    bool log_x_ = true;
    bool log_y_ = true;

    std::vector<FilterNode> nodes_;
    int  drag_node_   = -1;
    int  hover_node_  = -1;
    bool drag_cutoff_ = false;
    bool drag_res_    = false;
    bool need_sync_   = true;
    bool show_type_menu_ = false;
    int  menu_seg_    = -1; // segment index whose filter mode is being edited
    int  menu_x_      = 0;
    int  menu_y_      = 0;

    // Stable editor-owned UI state (never jumps around during playback!)
    uint8_t edit_res_    = 6;
    uint8_t edit_route_  = 0x01; // bit 0=CH1, 1=CH2, 2=CH3
    int     sel_node_    = 0;    // selected node for stable top-graph preview
    int     total_ticks_ = 32;   // tick span shown on X axis

    static constexpr int W = 620;
    static constexpr int H = 500; // Tall editor for high-precision filter control!

    // Layout rects (left/bottom margins leave room for hex cutoff & tick axis labels)
    static constexpr int GX = 42, GY = 36,  GW = W - 62, GH = 128; // Response curve
    static constexpr int TX = 42, TY = 180, TW = W - 62, TH = 256; // Tall Serum-2 breakpoint editor
};

} // namespace st64
