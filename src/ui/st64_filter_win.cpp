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
        // Steep log curve: low cutoffs (0..0x40) get huge vertical space!
        return std::pow(norm, 2.5f);
    }
    return norm;
}

int FilterWindow::val_to_y(float val, int ty, int th) const {
    val = std::clamp(val, 0.0f, 1.0f);
    float disp = log_y_ ? std::pow(val, 1.0f / 2.5f) : val;
    return ty + th - 8 - static_cast<int>(disp * (th - 16));
}

float FilterWindow::x_to_t(int mx, int tx, int tw) const {
    float norm = std::clamp((mx - (tx + 8)) / static_cast<float>(tw - 16), 0.0f, 1.0f);
    if (log_x_) {
        // Steep log time axis: early attack ticks (fast snare/kick!) spread wide on the left!
        return std::pow(norm, 2.2f);
    }
    return norm;
}

int FilterWindow::t_to_x(float t, int tx, int tw) const {
    t = std::clamp(t, 0.0f, 1.0f);
    float disp = log_x_ ? std::pow(t, 1.0f / 2.2f) : t;
    return tx + 8 + static_cast<int>(disp * (tw - 16));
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
        int nx = t_to_x(nodes_[i].t, TX, TW);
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
    struct RawPt { int tick; int cut; uint8_t mode; };
    std::vector<FilterNode> loaded;
    int ptr = start_row_;
    int cut = 1024;
    int total_ticks = 0;
    uint8_t cur_mode = 1; // LP default
    bool after_ctrl = false;
    std::vector<RawPt> pts;
    for (int step = 0; step < 32 && ptr < MAX_TABLELEN; ++step) {
        uint8_t lt = song.ltable[FTBL][ptr];
        uint8_t rt = song.rtable[FTBL][ptr];
        if (lt == 0xFF) break;
        if (lt == 0 && rt == 0) {
            // Treat trailing 00 00 as end-of-table, but allow an active 00 00 cutoff reset mid-table
            if (ptr + 1 >= MAX_TABLELEN || (song.ltable[FTBL][ptr + 1] == 0 && song.rtable[FTBL][ptr + 1] == 0)) break;
        }
        if (lt >= 0x80 && lt <= 0xFE) {
            // Preserve real mode, resonance & routing from existing FTBL row!
            cur_mode    = static_cast<uint8_t>((lt >> 4) & 0x07);
            edit_res_   = static_cast<uint8_t>((rt >> 4) & 0x0F);
            edit_route_ = static_cast<uint8_t>(rt & 0x07);
            // A subsequent 00 xx row combines on the same tick in GT2; otherwise ctrl consumes 1 tick
            if (!pts.empty() && (ptr + 1 >= MAX_TABLELEN || song.ltable[FTBL][ptr + 1] != 0x00)) {
                total_ticks += 1;
            }
            after_ctrl = true;
        } else if (lt == 0x00) {
            // GT2: 00 xx after ctrl executes on the same tick; standalone 00 xx takes 1 tick
            if (!after_ctrl && !pts.empty()) {
                total_ticks += 1;
            }
            cut = rt << 3;
            pts.push_back({total_ticks, cut, cur_mode});
            after_ctrl = false;
        } else if (lt < 0x80) {
            int delta = static_cast<int8_t>(rt);
            if (pts.empty()) pts.push_back({total_ticks, cut, cur_mode});
            total_ticks += lt;
            // GT2 FTBL delta is in 8-bit $D416 units (<< 3 for 11-bit)
            cut = std::clamp(cut + (delta << 3) * lt, 0, 2047);
            pts.push_back({total_ticks, cut, cur_mode});
            after_ctrl = false;
        }
        ptr++;
    }
    if (pts.size() == 1) {
        // Static single cutoff value -> show flat line across the graph
        total_ticks_ = 32;
        loaded.push_back({0.0f, pts[0].cut / 2047.0f, pts[0].mode});
        loaded.push_back({1.0f, pts[0].cut / 2047.0f, pts[0].mode});
        nodes_ = loaded;
    } else if (pts.size() >= 2 && total_ticks > 0) {
        total_ticks_ = total_ticks;
        for (auto& pr : pts) {
            loaded.push_back({pr.tick / static_cast<float>(total_ticks), pr.cut / 2047.0f, pr.mode});
        }
        nodes_ = loaded;
    } else {
        total_ticks_ = 32;
        init_default_nodes();
    }
    sel_node_ = 0;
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

    const float total_ticks = static_cast<float>(std::max(4, total_ticks_));
    // GT2 FTBL stores cutoff & ramp delta in 8-bit $D416 units (0..255)
    int prev_cut = std::clamp(static_cast<int>(std::round(nodes_[0].val * 255.0f)), 0, 255);
    for (size_t i = 1; i < nodes_.size() && w < MAX_TABLELEN - 2; ++i) {
        uint8_t seg_mode = nodes_[i - 1].mode & 0x07;
        if (seg_mode != last_mode) {
            song.ltable[FTBL][w] = static_cast<uint8_t>(0x80 | (seg_mode << 4));
            song.rtable[FTBL][w] = cur_res_route;
            last_mode = seg_mode;
            w++;
        }
        int dur = std::max(1, static_cast<int>(std::round((nodes_[i].t - nodes_[i - 1].t) * total_ticks)));
        int target_cut = std::clamp(static_cast<int>(std::round(nodes_[i].val * 255.0f)), 0, 255);
        int delta = std::clamp(static_cast<int>(std::round((target_cut - prev_cut) / static_cast<float>(dur))), -127, 127);
        song.ltable[FTBL][w] = static_cast<uint8_t>(std::min(dur, 127));
        song.rtable[FTBL][w] = static_cast<uint8_t>(static_cast<int8_t>(delta));
        prev_cut = std::clamp(prev_cut + delta * dur, 0, 255);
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
                    sel_node_ = hit;
                } else if (nodes_.size() < 12) {
                    FilterNode nn;
                    nn.t = x_to_t(mx, TX, TW);
                    nn.val = y_to_val(my, TY, TH);
                    // Inherit the filter mode of the segment where the node is inserted
                    for (int i = 0; i < static_cast<int>(nodes_.size()) - 1; ++i) {
                        if (nn.t >= nodes_[i].t && nn.t <= nodes_[i + 1].t) {
                            nn.mode = nodes_[i].mode;
                            break;
                        }
                    }
                    nodes_.push_back(nn);
                    std::sort(nodes_.begin(), nodes_.end(), [](const FilterNode& a, const FilterNode& b) {
                        return a.t < b.t;
                    });
                    drag_node_ = find_node_at(mx, my);
                    sel_node_ = drag_node_ >= 0 ? drag_node_ : 0;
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
                float tn = x_to_t(mx, TX, TW);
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
                float lo = nodes_[drag_node_ - 1].t + 0.01f;
                float hi = nodes_[drag_node_ + 1].t - 0.01f;
                nodes_[drag_node_].t = std::clamp(x_to_t(mx, TX, TW), lo, hi);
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
        {'C', {7,4,4,4,7}}, {'H', {5,5,7,5,5}}, {'0', {7,5,5,5,7}},
        {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}}, {'3', {7,1,7,1,7}},
        {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}}, {'6', {7,4,7,5,7}},
        {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}}, {'9', {7,5,7,1,7}},
        {'R', {7,5,6,5,5}}, {'E', {7,4,6,4,7}}, {'S', {7,4,7,1,7}},
        {'N', {5,7,7,5,5}}, {'I', {7,2,2,2,7}}, {'P', {7,5,7,4,4}},
        {'B', {6,5,6,5,6}}, {'F', {7,4,6,4,4}}, {'T', {7,2,2,2,2}},
        {'A', {7,5,7,5,5}}, {'D', {6,5,5,5,6}}, {'+', {0,2,7,2,0}},
        {':', {0,2,0,2,0}}, {'-', {0,0,7,0,0}},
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

    // Stable FTBL row & active node readout (CUT xx / Txx)
    int info_idx = (drag_node_ >= 0) ? drag_node_ : ((hover_node_ >= 0) ? hover_node_ : sel_node_);
    info_idx = std::clamp(info_idx, 0, std::max(0, static_cast<int>(nodes_.size()) - 1));
    int info_cut = nodes_.empty() ? 0 : std::clamp(static_cast<int>(std::round(nodes_[info_idx].val * 255.0f)), 0, 255);
    int info_tick = nodes_.empty() ? 0 : static_cast<int>(std::round(nodes_[info_idx].t * total_ticks_));
    char hdr_buf[32];
    std::snprintf(hdr_buf, sizeof(hdr_buf), "F:%02X C:%02X T:%02d", start_row_ + 1, info_cut, info_tick);
    SDL_SetRenderDrawColor(renderer_, 180, 235, 255, 255);
    draw_tiny_text(renderer_, 192, 12, hdr_buf);

    // Active filter type badge (shows editor's selected node mode stably!)
    uint8_t badge_mode = nodes_.empty() ? 1 : (nodes_[std::clamp(info_idx, 0, (int)nodes_.size() - 1)].mode & 0x07);
    const char* fmode_lbl = Player::filter_mode_name(badge_mode);
    SDL_Rect fbadge{W - 92, 6, 72, 22};
    SDL_SetRenderDrawColor(renderer_, 28, 52, 84, 255);
    SDL_RenderFillRect(renderer_, &fbadge);
    SDL_SetRenderDrawColor(renderer_, 100, 210, 255, 255);
    SDL_RenderDrawRect(renderer_, &fbadge);
    SDL_SetRenderDrawColor(renderer_, 255, 240, 120, 255);
    draw_tiny_text(renderer_, W - 82, 12, fmode_lbl);

    // -------------------------------------------------------------------------
    // Top panel: Stable Editor SID Frequency Response Curve
    // (Uses selected node's cutoff/mode + editor's RES; live playback shown as dim dot!)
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

    uint16_t cutoff = nodes_.empty() ? 1024 : static_cast<uint16_t>(std::clamp(static_cast<int>(nodes_[info_idx].val * 2047.0f), 0, 2047));
    uint8_t  res    = edit_res_ & 0x0F;
    uint8_t  ftype  = static_cast<uint8_t>((badge_mode & 0x07) << 4);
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

    // Dim ghost line for live playing cutoff
    float live_fc = std::clamp(player.filter_cutoff() / 2047.0f, 0.02f, 0.98f);
    int lcx = freq_to_x(live_fc, GX, GW);
    SDL_SetRenderDrawColor(renderer_, 120, 110, 45, 255);
    SDL_RenderDrawLine(renderer_, lcx, GY + 2, lcx, GY + GH - 2);

    // Bright stable marker for the edited node's cutoff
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

    // True LOG-warped grid lines!
    // When LOG X is ON, early ticks (snare/kick attack) spread far apart on the left.
    // When LOG Y is ON, low cutoffs (0..0x40) spread far apart at the bottom.
    static const float kGridTicks[8] = { 0.0625f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f };
    SDL_SetRenderDrawColor(renderer_, 32, 48, 82, 255);
    for (int i = 0; i < 8; ++i) {
        int x = t_to_x(kGridTicks[i], TX, TW);
        SDL_RenderDrawLine(renderer_, x, TY, x, TY + TH);
    }
    static const float kGridVals[7] = { 0.0625f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f };
    for (int j = 0; j < 7; ++j) {
        int y = val_to_y(kGridVals[j], TY, TH);
        SDL_RenderDrawLine(renderer_, TX, y, TX + TW, y);
    }

    // Color-coded filled envelope + lines per segment filter mode (Serum 2 style!)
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
        int x0 = t_to_x(nodes_[i - 1].t, TX, TW);
        int y0 = val_to_y(nodes_[i - 1].val, TY, TH);
        int x1 = t_to_x(nodes_[i].t, TX, TW);
        int y1 = val_to_y(nodes_[i].val, TY, TH);
        uint8_t m = nodes_[i - 1].mode & 0x07;

        // Subtle shaded fill under each segment so the envelope shape reads instantly
        int span = std::max(1, x1 - x0);
        SDL_SetRenderDrawColor(renderer_, kModeColors[m][0] / 4, kModeColors[m][1] / 4, kModeColors[m][2] / 4, 255);
        for (int xx = x0; xx <= x1; ++xx) {
            float u = static_cast<float>(xx - x0) / static_cast<float>(span);
            int yy = static_cast<int>(y0 + (y1 - y0) * u);
            SDL_RenderDrawLine(renderer_, xx, yy, xx, TY + TH - 2);
        }

        SDL_SetRenderDrawColor(renderer_, kModeColors[m][0], kModeColors[m][1], kModeColors[m][2], 255);
        SDL_RenderDrawLine(renderer_, x0, y0, x1, y1);
        SDL_RenderDrawLine(renderer_, x0, y0 + 1, x1, y1 + 1);
        // Tiny filter-mode label right above midpoint of each segment (when wide enough)
        if (x1 - x0 >= 30) {
            int mx_lbl = (x0 + x1) / 2 - 8;
            int my_lbl = std::max(TY + 4, (y0 + y1) / 2 - 14);
            draw_tiny_text(renderer_, mx_lbl, my_lbl, Player::filter_mode_name(m));
        }
    }

    // Y-axis hex cutoff labels (real SID $D416 values!)
    static const struct { float v; const char* lbl; } kYLabels[] = {
        {1.0f, "FF"}, {0.5f, "80"}, {0.25f, "40"}, {0.125f, "20"}, {0.0f, "00"}
    };
    SDL_SetRenderDrawColor(renderer_, 120, 175, 220, 255);
    for (auto& yl : kYLabels) {
        int yy = val_to_y(yl.v, TY, TH);
        draw_tiny_text(renderer_, 18, std::clamp(yy - 5, TY, TY + TH - 11), yl.lbl);
    }

    // X-axis tick labels (real tick numbers!)
    for (int i = 0; i < 4; ++i) {
        float tn = (i == 0) ? 0.0f : (i == 1 ? 0.25f : (i == 2 ? 0.5f : 1.0f));
        int xx = t_to_x(tn, TX, TW);
        char tlbl[8];
        std::snprintf(tlbl, sizeof(tlbl), "%d", static_cast<int>(std::round(tn * total_ticks_)));
        draw_tiny_text(renderer_, std::clamp(xx - 6, TX, TX + TW - 16), TY + TH + 5, tlbl);
    }

    // Node handles (larger + glowing outer ring when selected/hovered/dragged)
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
        int nx = t_to_x(nodes_[i].t, TX, TW);
        int ny = val_to_y(nodes_[i].val, TY, TH);
        bool active = (i == drag_node_ || i == hover_node_);
        bool selected = (i == sel_node_);
        if (active || selected) {
            SDL_Rect ring{nx - 8, ny - 8, 17, 17};
            SDL_SetRenderDrawColor(renderer_, 255, 230, 80, 255);
            SDL_RenderDrawRect(renderer_, &ring);
        }
        int sz = active ? 6 : 5;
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
    // Uses the clicked segment's OWN mode (never jumps around during playback!)
    if (show_type_menu_) {
        const char* names[8] = {"OFF", "LP", "BP", "LP+BP", "HP", "NOTCH", "BP+HP", "ALL"};
        int cur_mode = (menu_seg_ >= 0 && menu_seg_ < static_cast<int>(nodes_.size()))
            ? (nodes_[menu_seg_].mode & 0x07)
            : 1;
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
