#include "st64_filter_win.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace st64 {

FilterWindow::FilterWindow() {
    init_default_nodes();
}

FilterWindow::~FilterWindow() {
    close();
}

void FilterWindow::init_default_nodes() {
    nodes_ = {
        {0.00f, 0.85f},
        {0.25f, 0.35f},
        {0.60f, 0.18f},
        {1.00f, 0.12f}
    };
}

void FilterWindow::open(int ftbl_start_row) {
    start_row_ = std::clamp(ftbl_start_row, 0, MAX_TABLELEN - 1);
    need_sync_ = true;
    if (window_) {
        char title[96];
        std::snprintf(title, sizeof(title), "ST64 Virtual SID Filter (Serum-2 Curve) - FTBL %02X", start_row_ + 1);
        SDL_SetWindowTitle(window_, title);
        SDL_RaiseWindow(window_);
        return;
    }
    char title[96];
    std::snprintf(title, sizeof(title), "ST64 Virtual SID Filter (Serum-2 Curve) - FTBL %02X", start_row_ + 1);
    window_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN);
    if (!window_) return;
    win_id_ = SDL_GetWindowID(window_);
    // Software renderer on secondary popup window avoids D3D/GL multi-context crashes in SDL2-compat/SDL3!
    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
}

void FilterWindow::close() {
    if (renderer_) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
    if (window_)   { SDL_DestroyWindow(window_);    window_ = nullptr; }
    win_id_ = 0;
    drag_node_ = -1;
    hover_node_ = -1;
    drag_cutoff_ = false;
}

float FilterWindow::y_to_val(int my, int ty, int th) const {
    float norm = 1.0f - std::clamp((my - (ty + 8)) / static_cast<float>(th - 16), 0.0f, 1.0f);
    if (log_y_) {
        // Inverse log curve so low cutoffs have wide visual resolution!
        return std::pow(norm, 2.2f);
    }
    return norm;
}

int FilterWindow::val_to_y(float val, int ty, int th) const {
    val = std::clamp(val, 0.0f, 1.0f);
    float disp = log_y_ ? std::pow(val, 1.0f / 2.2f) : val;
    return ty + th - 8 - static_cast<int>(disp * (th - 16));
}

float FilterWindow::x_to_freq(int mx, int gx, int gw) const {
    float norm = std::clamp((mx - gx) / static_cast<float>(gw - 1), 0.0f, 1.0f);
    if (log_x_) {
        return std::pow(norm, 2.0f);
    }
    return norm;
}

int FilterWindow::freq_to_x(float f, int gx, int gw) const {
    f = std::clamp(f, 0.0f, 1.0f);
    float disp = log_x_ ? std::sqrt(f) : f;
    return gx + static_cast<int>(disp * (gw - 1));
}

int FilterWindow::find_node_at(int mx, int my) const {
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
        int nx = TX + 8 + static_cast<int>(nodes_[i].t * (TW - 16));
        int ny = val_to_y(nodes_[i].val, TY, TH);
        int dx = mx - nx, dy = my - ny;
        if (dx * dx + dy * dy <= 10 * 10) return i;
    }
    return -1;
}

void FilterWindow::load_nodes_from_ftbl(const Song& song) {
    // Check if FTBL starting at start_row_ already has data; otherwise keep crisp default curve
    bool has_data = false;
    for (int i = 0; i < 6 && start_row_ + i < MAX_TABLELEN; ++i) {
        if (song.ltable[FTBL][start_row_ + i] || song.rtable[FTBL][start_row_ + i]) {
            has_data = true;
            break;
        }
    }
    if (!has_data) {
        init_default_nodes();
        return;
    }
    std::vector<FilterNode> loaded;
    int ptr = start_row_;
    int cut = 1024;
    int total_ticks = 0;
    std::vector<std::pair<int, int>> pts;
    for (int step = 0; step < 12 && ptr < MAX_TABLELEN; ++step) {
        uint8_t lt = song.ltable[FTBL][ptr];
        uint8_t rt = song.rtable[FTBL][ptr];
        if (lt == 0xFF || (lt == 0 && rt == 0)) break;
        if (lt == 0x00) {
            cut = rt << 3;
            pts.push_back({total_ticks, cut});
        } else if (lt < 0x80) {
            int delta = static_cast<int8_t>(rt);
            if (pts.empty()) pts.push_back({total_ticks, cut});
            total_ticks += lt;
            cut = std::clamp(cut + delta * lt, 0, 2047);
            pts.push_back({total_ticks, cut});
        }
        ptr++;
    }
    if (pts.size() >= 2 && total_ticks > 0) {
        for (auto& pr : pts) {
            loaded.push_back({pr.first / static_cast<float>(total_ticks), pr.second / 2047.0f});
        }
        nodes_ = loaded;
    } else {
        init_default_nodes();
    }
}

void FilterWindow::apply_nodes_to_ftbl(Song& song) {
    if (nodes_.size() < 2) return;
    // Sort by time
    std::sort(nodes_.begin(), nodes_.end(), [](const FilterNode& a, const FilterNode& b) {
        return a.t < b.t;
    });
    nodes_.front().t = 0.0f;
    nodes_.back().t  = 1.0f;

    // Encode directly into FTBL starting at start_row_:
    // Each segment emits a SID filter-mode switch (0x80|(mode<<4), ctrl) when mode changes,
    // followed by <dur> <signed_delta_per_tick>.
    int w = start_row_;
    if (w >= MAX_TABLELEN) return;
    // Use the stable editor-owned resonance & channel routing (never flickers during playback!)
    uint8_t cur_res_route = static_cast<uint8_t>(((edit_res_ & 0x0F) << 4) | (edit_route_ & 0x07));

    uint8_t last_mode = 0xFF;
    // Initial mode switch if node 0 has explicit mode
    if (w < MAX_TABLELEN - 2) {
        song.ltable[FTBL][w] = static_cast<uint8_t>(0x80 | ((nodes_[0].mode & 0x07) << 4));
        song.rtable[FTBL][w] = cur_res_route;
        last_mode = nodes_[0].mode & 0x07;
        w++;
    }
    song.ltable[FTBL][w] = 0x00;
    song.rtable[FTBL][w] = static_cast<uint8_t>(std::clamp(static_cast<int>(nodes_[0].val * 255.0f), 1, 255));
    w++;

    const float total_ticks = 32.0f;
    int prev_cut = static_cast<int>(nodes_[0].val * 2047.0f);
    for (size_t i = 1; i < nodes_.size() && w < MAX_TABLELEN - 2; ++i) {
        uint8_t seg_mode = nodes_[i - 1].mode & 0x07;
        if (seg_mode != last_mode) {
            song.ltable[FTBL][w] = static_cast<uint8_t>(0x80 | (seg_mode << 4));
            song.rtable[FTBL][w] = cur_res_route;
            last_mode = seg_mode;
            w++;
        }
        int dur = std::max(1, static_cast<int>(std::round((nodes_[i].t - nodes_[i - 1].t) * total_ticks)));
        int target_cut = static_cast<int>(std::round(nodes_[i].val * 2047.0f));
        int delta = std::clamp(static_cast<int>(std::round((target_cut - prev_cut) / static_cast<float>(dur))), -127, 127);
        song.ltable[FTBL][w] = static_cast<uint8_t>(std::min(dur, 127));
        song.rtable[FTBL][w] = static_cast<uint8_t>(static_cast<int8_t>(delta));
        prev_cut = std::clamp(prev_cut + delta * dur, 0, 2047);
        w++;
    }
    if (w < MAX_TABLELEN) {
        song.ltable[FTBL][w] = 0xFF;
        song.rtable[FTBL][w] = static_cast<uint8_t>(start_row_ + 1);
    }

    // Also mirror the first node's cutoff into any smart-filter bass for instant audition!
    uint8_t cut8 = static_cast<uint8_t>(std::clamp(static_cast<int>(nodes_[0].val * 255.0f), 1, 255));
    for (int i = 1; i < MAX_INSTR; ++i) {
        if (song.instr[i].smart.flt_route) {
            song.instr[i].smart.flt_cutoff = cut8;
        }
    }
}

void FilterWindow::handle_event(const SDL_Event& ev, Song& song, Player& player) {
    if (!window_) return;
    if (need_sync_) {
        load_nodes_from_ftbl(song);
        need_sync_ = false;
    }

    if (ev.type == SDL_WINDOWEVENT && ev.window.windowID == win_id_) {
        if (ev.window.event == SDL_WINDOWEVENT_CLOSE) { close(); return; }
    }

    // LOG X / LOG Y toggle buttons (top-left bar)
    const SDL_Rect btn_logx{20, 6, 74, 22};
    const SDL_Rect btn_logy{102, 6, 74, 22};
    const SDL_Rect res_bar{220, 464, 380, 22};
    auto in_rect = [](int mx, int my, const SDL_Rect& r) {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    };
    auto apply_res = [&](int mx) {
        float norm = std::clamp((mx - 222) / 376.0f, 0.0f, 1.0f);
        edit_res_ = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(norm * 15.0f)), 0, 15));
        player.set_filter_res(edit_res_);
        for (int i = 1; i < MAX_INSTR; ++i) {
            if (song.instr[i].smart.flt_route) song.instr[i].smart.flt_res = edit_res_;
        }
        apply_nodes_to_ftbl(song);
    };

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.windowID == win_id_) {
        int mx = ev.button.x, my = ev.button.y;

        // Handle right-click filter-type popup menu (all 8 SID filter combinations!)
        if (show_type_menu_) {
            const int mw = 112, mh = 8 * 20 + 4;
            int bx = std::clamp(menu_x_, 4, W - mw - 4);
            int by = std::clamp(menu_y_, 4, H - mh - 4);
            if (mx >= bx && mx < bx + mw && my >= by && my < by + mh) {
                int sel = (my - by - 2) / 20;
                sel = std::clamp(sel, 0, 7);
                if (menu_seg_ >= 0 && menu_seg_ < static_cast<int>(nodes_.size())) {
                    nodes_[menu_seg_].mode = static_cast<uint8_t>(sel);
                }
                player.set_filter_type(static_cast<uint8_t>(sel));
                apply_nodes_to_ftbl(song);
            }
            show_type_menu_ = false;
            menu_seg_ = -1;
            return;
        }

        if (ev.button.button == SDL_BUTTON_LEFT) {
            if (in_rect(mx, my, btn_logx)) { log_x_ = !log_x_; return; }
            if (in_rect(mx, my, btn_logy)) { log_y_ = !log_y_; return; }

            // CH1 / CH2 / CH3 routing buttons (bottom-left)
            for (int c = 0; c < 3; ++c) {
                SDL_Rect led{20 + c * 62, 464, 52, 22};
                if (in_rect(mx, my, led)) {
                    edit_route_ ^= static_cast<uint8_t>(1u << c);
                    player.toggle_filter_channel(c);
                    apply_nodes_to_ftbl(song);
                    return;
                }
            }

            // Resonance bar click/drag (bottom-right)
            if (in_rect(mx, my, res_bar)) {
                drag_res_ = true;
                apply_res(mx);
                return;
            }

            // Check top response curve drag (live cutoff)
            if (mx >= GX && mx < GX + GW && my >= GY && my < GY + GH) {
                drag_cutoff_ = true;
                float f = x_to_freq(mx, GX, GW);
                player.set_filter_cutoff(static_cast<uint16_t>(std::clamp(static_cast<int>(f * 2047.0f), 0, 2047)));
                if (!nodes_.empty()) {
                    nodes_[0].val = std::clamp(f, 0.01f, 1.0f);
                    apply_nodes_to_ftbl(song);
                }
                return;
            }

            // Serum-2 breakpoint editor (bottom panel)
            if (mx >= TX && mx < TX + TW && my >= TY && my < TY + TH) {
                int hit = find_node_at(mx, my);
                if (hit >= 0) {
                    drag_node_ = hit;
                } else if (nodes_.size() < 12) {
                    FilterNode nn;
                    nn.t = std::clamp((mx - (TX + 8)) / static_cast<float>(TW - 16), 0.0f, 1.0f);
                    nn.val = y_to_val(my, TY, TH);
                    nodes_.push_back(nn);
                    std::sort(nodes_.begin(), nodes_.end(), [](const FilterNode& a, const FilterNode& b) {
                        return a.t < b.t;
                    });
                    drag_node_ = find_node_at(mx, my);
                    apply_nodes_to_ftbl(song);
                }
                return;
            }
        } else if (ev.button.button == SDL_BUTTON_RIGHT) {
            int hit = find_node_at(mx, my);
            if (hit > 0 && hit < static_cast<int>(nodes_.size()) - 1 && nodes_.size() > 2) {
                nodes_.erase(nodes_.begin() + hit);
                hover_node_ = -1;
                apply_nodes_to_ftbl(song);
            } else if (mx >= TX && mx < TX + TW && my >= TY && my < TY + TH) {
                // Find which segment (between node i and node i+1) was right-clicked!
                float tn = std::clamp((mx - (TX + 8)) / static_cast<float>(TW - 16), 0.0f, 1.0f);
                menu_seg_ = 0;
                for (int i = 0; i < static_cast<int>(nodes_.size()) - 1; ++i) {
                    if (tn >= nodes_[i].t && tn <= nodes_[i + 1].t) { menu_seg_ = i; break; }
                }
                show_type_menu_ = true;
                menu_x_ = mx;
                menu_y_ = my;
            }
        }
    } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.windowID == win_id_) {
        drag_node_ = -1;
        drag_cutoff_ = false;
        drag_res_ = false;
    } else if (ev.type == SDL_MOUSEMOTION && ev.motion.windowID == win_id_) {
        int mx = ev.motion.x, my = ev.motion.y;
        hover_node_ = find_node_at(mx, my);
        if (drag_res_) {
            apply_res(mx);
        } else if (drag_cutoff_) {
            float f = x_to_freq(mx, GX, GW);
            player.set_filter_cutoff(static_cast<uint16_t>(std::clamp(static_cast<int>(f * 2047.0f), 0, 2047)));
            if (!nodes_.empty()) {
                nodes_[0].val = std::clamp(f, 0.01f, 1.0f);
                apply_nodes_to_ftbl(song);
            }
        } else if (drag_node_ >= 0 && drag_node_ < static_cast<int>(nodes_.size())) {
            if (drag_node_ == 0) {
                nodes_[drag_node_].t = 0.0f;
            } else if (drag_node_ == static_cast<int>(nodes_.size()) - 1) {
                nodes_[drag_node_].t = 1.0f;
            } else {
                float lo = nodes_[drag_node_ - 1].t + 0.02f;
                float hi = nodes_[drag_node_ + 1].t - 0.02f;
                nodes_[drag_node_].t = std::clamp((mx - (TX + 8)) / static_cast<float>(TW - 16), lo, hi);
            }
            nodes_[drag_node_].val = y_to_val(my, TY, TH);
            apply_nodes_to_ftbl(song);
        }
    }
}

// Tiny crisp 3x5 bitmap label drawer for button labels (LOG X, LOG Y, CH1..3)
static void draw_tiny_char(SDL_Renderer* r, int x, int y, char c) {
    static const struct { char ch; uint8_t rows[5]; } kGlyphs[] = {
        {'L', {4,4,4,4,7}}, {'O', {7,5,5,5,7}}, {'G', {7,4,5,5,7}},
        {'X', {5,5,2,5,5}}, {'Y', {5,5,2,2,2}}, {' ', {0,0,0,0,0}},
        {'C', {7,4,4,4,7}}, {'H', {5,5,7,5,5}}, {'1', {2,6,2,2,7}},
        {'2', {7,1,7,4,7}}, {'3', {7,1,7,1,7}}, {'R', {7,5,6,5,5}},
        {'E', {7,4,6,4,7}}, {'S', {7,4,7,1,7}}, {'N', {5,7,7,5,5}},
        {'I', {7,2,2,2,7}}, {'P', {7,5,7,4,4}}, {'B', {6,5,6,5,6}},
        {'F', {7,4,6,4,4}}, {'T', {7,2,2,2,2}}, {'A', {7,5,7,5,5}},
        {'+', {0,2,7,2,0}},
    };
    for (auto& g : kGlyphs) {
        if (g.ch != c) continue;
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 3; ++col) {
                if ((g.rows[row] >> (2 - col)) & 1) {
                    SDL_Rect px{x + col * 2, y + row * 2, 2, 2};
                    SDL_RenderFillRect(r, &px);
                }
            }
        }
        return;
    }
}
static void draw_tiny_text(SDL_Renderer* r, int x, int y, const char* s) {
    while (*s) { draw_tiny_char(r, x, y, *s++); x += 8; }
}

void FilterWindow::render(const Song& song, const Player& player) {
    if (!window_ || !renderer_) return;
    if (need_sync_) {
        load_nodes_from_ftbl(song);
        need_sync_ = false;
    }

    SDL_SetRenderDrawColor(renderer_, 8, 12, 24, 255);
    SDL_RenderClear(renderer_);

    // -------------------------------------------------------------------------
    // Top control bar: LOG X and LOG Y buttons
    // -------------------------------------------------------------------------
    auto draw_btn = [&](int x, int y, int w, int h, const char* lbl, bool active) {
        SDL_Rect r{x, y, w, h};
        if (active) SDL_SetRenderDrawColor(renderer_, 40, 170, 100, 255);
        else        SDL_SetRenderDrawColor(renderer_, 24, 36, 62, 255);
        SDL_RenderFillRect(renderer_, &r);
        SDL_SetRenderDrawColor(renderer_, active ? 180 : 90, active ? 255 : 150, active ? 200 : 210, 255);
        SDL_RenderDrawRect(renderer_, &r);
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
        draw_tiny_text(renderer_, x + 16, y + 6, lbl);
    };
    draw_btn(20, 6, 74, 22, "LOG X", log_x_);
    draw_btn(102, 6, 74, 22, "LOG Y", log_y_);
    // Active filter type badge (shows editor's node-0 mode stably!)
    const char* fmode_lbl = Player::filter_mode_name(nodes_.empty() ? 1 : (nodes_[0].mode & 0x07));
    SDL_Rect fbadge{W - 110, 6, 90, 22};
    SDL_SetRenderDrawColor(renderer_, 28, 52, 84, 255);
    SDL_RenderFillRect(renderer_, &fbadge);
    SDL_SetRenderDrawColor(renderer_, 100, 210, 255, 255);
    SDL_RenderDrawRect(renderer_, &fbadge);
    SDL_SetRenderDrawColor(renderer_, 255, 240, 120, 255);
    draw_tiny_text(renderer_, W - 98, 12, fmode_lbl);

    // -------------------------------------------------------------------------
    // Top panel: Live SID Frequency Response Curve
    // -------------------------------------------------------------------------
    SDL_Rect gbox{GX, GY, GW, GH};
    SDL_SetRenderDrawColor(renderer_, 14, 22, 42, 255);
    SDL_RenderFillRect(renderer_, &gbox);

    SDL_SetRenderDrawColor(renderer_, 28, 44, 72, 255);
    for (int i = 1; i < 8; ++i) {
        int x = GX + (GW * i) / 8;
        SDL_RenderDrawLine(renderer_, x, GY, x, GY + GH);
    }
    for (int j = 1; j < 4; ++j) {
        int y = GY + (GH * j) / 4;
        SDL_RenderDrawLine(renderer_, GX, y, GX + GW, y);
    }

    uint16_t cutoff = player.filter_cutoff();
    uint8_t  res    = static_cast<uint8_t>((player.filter_ctrl() >> 4) & 0x0F);
    uint8_t  ftype  = static_cast<uint8_t>(player.filter_type() & 0x70);
    bool lp = (ftype & 0x10) != 0, bp = (ftype & 0x20) != 0, hp = (ftype & 0x40) != 0;
    if (!lp && !bp && !hp) lp = true;

    float fc = std::clamp(cutoff / 2047.0f, 0.02f, 0.98f);
    float q  = 0.6f + (res / 15.0f) * 3.8f;

    int prev_y = GY + GH / 2;
    for (int i = 0; i < GW; ++i) {
        float f = std::max(0.008f, x_to_freq(GX + i, GX, GW));
        float r = f / fc;
        float r2 = r * r;
        float denom = std::sqrt((1.0f - r2) * (1.0f - r2) + (r / q) * (r / q));
        float mag = 0.0f; int cnt = 0;
        if (lp) { mag += 1.0f / std::max(0.08f, denom); cnt++; }
        if (bp) { mag += (r / q) / std::max(0.08f, denom); cnt++; }
        if (hp) { mag += r2 / std::max(0.08f, denom); cnt++; }
        mag /= std::max(1, cnt);
        float norm = std::clamp(mag / 2.2f, 0.0f, 1.0f);
        int y = val_to_y(norm, GY, GH);
        SDL_SetRenderDrawColor(renderer_, 20, 95, 130, 120);
        SDL_RenderDrawLine(renderer_, GX + i, y, GX + i, GY + GH - 2);
        SDL_SetRenderDrawColor(renderer_, 100, 255, 255, 255);
        if (i > 0) SDL_RenderDrawLine(renderer_, GX + i - 1, prev_y, GX + i, y);
        prev_y = y;
    }

    int cx = freq_to_x(fc, GX, GW);
    SDL_SetRenderDrawColor(renderer_, 255, 230, 80, 255);
    SDL_RenderDrawLine(renderer_, cx, GY, cx, GY + GH);
    SDL_SetRenderDrawColor(renderer_, 70, 190, 220, 255);
    SDL_RenderDrawRect(renderer_, &gbox);

    // -------------------------------------------------------------------------
    // Bottom panel: Serum 2-style Editable Breakpoint Curve (L-click add/drag, R-click del)
    // -------------------------------------------------------------------------
    SDL_Rect tbox{TX, TY, TW, TH};
    SDL_SetRenderDrawColor(renderer_, 12, 18, 36, 255);
    SDL_RenderFillRect(renderer_, &tbox);

    // Grid lines
    SDL_SetRenderDrawColor(renderer_, 26, 38, 66, 255);
    for (int i = 1; i < 8; ++i) {
        int x = TX + (TW * i) / 8;
        SDL_RenderDrawLine(renderer_, x, TY, x, TY + TH);
    }
    for (int j = 1; j < 4; ++j) {
        int y = TY + (TH * j) / 4;
        SDL_RenderDrawLine(renderer_, TX, y, TX + TW, y);
    }

    // Color-coded connecting lines per segment filter mode!
    static const uint8_t kModeColors[8][3] = {
        {110, 110, 120}, // OFF   = gray
        { 85, 255, 140}, // LP    = green
        { 80, 230, 255}, // BP    = cyan
        {100, 180, 255}, // LP+BP = sky blue
        {255, 160,  70}, // HP    = orange
        {255, 100, 240}, // NOTCH = magenta
        {255, 240,  80}, // BP+HP = yellow
        {255, 255, 255}, // ALL   = white
    };
    for (size_t i = 1; i < nodes_.size(); ++i) {
        int x0 = TX + 8 + static_cast<int>(nodes_[i - 1].t * (TW - 16));
        int y0 = val_to_y(nodes_[i - 1].val, TY, TH);
        int x1 = TX + 8 + static_cast<int>(nodes_[i].t * (TW - 16));
        int y1 = val_to_y(nodes_[i].val, TY, TH);
        uint8_t m = nodes_[i - 1].mode & 0x07;
        SDL_SetRenderDrawColor(renderer_, kModeColors[m][0], kModeColors[m][1], kModeColors[m][2], 255);
        SDL_RenderDrawLine(renderer_, x0, y0, x1, y1);
        SDL_RenderDrawLine(renderer_, x0, y0 + 1, x1, y1 + 1);
        // Tiny filter-mode label right above midpoint of each segment
        int mx_lbl = (x0 + x1) / 2 - 8;
        int my_lbl = std::max(TY + 4, (y0 + y1) / 2 - 14);
        draw_tiny_text(renderer_, mx_lbl, my_lbl, Player::filter_mode_name(m));
    }

    // Node handles
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
        int nx = TX + 8 + static_cast<int>(nodes_[i].t * (TW - 16));
        int ny = val_to_y(nodes_[i].val, TY, TH);
        bool active = (i == drag_node_ || i == hover_node_);
        int sz = active ? 6 : 4;
        SDL_Rect nr{nx - sz, ny - sz, sz * 2 + 1, sz * 2 + 1};
        if (active) SDL_SetRenderDrawColor(renderer_, 255, 240, 90, 255);
        else        SDL_SetRenderDrawColor(renderer_, 120, 255, 255, 255);
        SDL_RenderFillRect(renderer_, &nr);
        SDL_SetRenderDrawColor(renderer_, 10, 14, 24, 255);
        SDL_RenderDrawRect(renderer_, &nr);
    }

    SDL_SetRenderDrawColor(renderer_, 70, 190, 220, 255);
    SDL_RenderDrawRect(renderer_, &tbox);

    // -------------------------------------------------------------------------
    // Bottom LEDs: Stable editor-owned CH1 / CH2 / CH3 routing + Resonance bar
    // (Never jumps around during playback!)
    // -------------------------------------------------------------------------
    const char* clbls[3] = {"CH1", "CH2", "CH3"};
    for (int c = 0; c < 3; ++c) {
        bool on = (edit_route_ & (1u << c)) != 0;
        SDL_Rect led{20 + c * 62, 464, 52, 22};
        if (on) SDL_SetRenderDrawColor(renderer_, 60, 210, 100, 255);
        else    SDL_SetRenderDrawColor(renderer_, 30, 40, 62, 255);
        SDL_RenderFillRect(renderer_, &led);
        SDL_SetRenderDrawColor(renderer_, 180, 220, 255, 255);
        SDL_RenderDrawRect(renderer_, &led);
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
        draw_tiny_text(renderer_, 34 + c * 62, 470, clbls[c]);
    }

    SDL_Rect rbg{220, 464, 380, 22};
    SDL_SetRenderDrawColor(renderer_, 24, 34, 55, 255);
    SDL_RenderFillRect(renderer_, &rbg);
    SDL_Rect rfg{222, 466, (376 * edit_res_) / 15, 18};
    SDL_SetRenderDrawColor(renderer_, 255, 200, 50, 255);
    SDL_RenderFillRect(renderer_, &rfg);
    SDL_SetRenderDrawColor(renderer_, 180, 220, 255, 255);
    SDL_RenderDrawRect(renderer_, &rbg);
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    draw_tiny_text(renderer_, 230, 470, "RES");

    // Right-click popup menu for all 8 SID filter type combinations
    if (show_type_menu_) {
        const char* names[8] = {"OFF", "LP", "BP", "LP+BP", "HP", "NOTCH", "BP+HP", "ALL"};
        int cur_mode = (player.filter_type() >> 4) & 0x07;
        const int mw = 112, mh = 8 * 20 + 4;
        int bx = std::clamp(menu_x_, 4, W - mw - 4);
        int by = std::clamp(menu_y_, 4, H - mh - 4);
        SDL_Rect bg{bx, by, mw, mh};
        SDL_SetRenderDrawColor(renderer_, 12, 20, 38, 255);
        SDL_RenderFillRect(renderer_, &bg);
        SDL_SetRenderDrawColor(renderer_, 110, 220, 255, 255);
        SDL_RenderDrawRect(renderer_, &bg);
        for (int i = 0; i < 8; ++i) {
            SDL_Rect row{bx + 2, by + 2 + i * 20, mw - 4, 18};
            if (i == cur_mode) {
                SDL_SetRenderDrawColor(renderer_, 40, 140, 90, 255);
                SDL_RenderFillRect(renderer_, &row);
            }
            SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
            draw_tiny_text(renderer_, bx + 12, by + 6 + i * 20, names[i]);
        }
    }

    SDL_RenderPresent(renderer_);
}

} // namespace st64
