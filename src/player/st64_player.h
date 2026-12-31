#pragma once
#include "st64_types.h"

namespace st64 {

class Player {
public:
    Player();

    void set_song(Song* s);
    Song* song() { return song_; }

    void play_song(int subsong = 0, int start_order_pos = 0);
    void play_pattern(int patt_num);
    void stop();
    bool is_playing() const { return playing_; }
    bool is_pattern_loop() const { return patt_loop_; }

    // Jam/preview single note on a channel
    void jam_note(int chn, uint8_t note, uint8_t instr_num);
    void jam_release(int chn);

    // Advance player by 1 subtick (called 50*mult Hz on PAL, 60*mult Hz on NTSC)
    void tick();

    // Access current SID shadow state
    const SidShadow& shadow() const { return shadow_; }
    SidShadow& shadow_mut() { return shadow_; }

    const ChannelState& channel(int c) const { return chn_[c]; }
    ChannelState& channel_mut(int c) { return chn_[c]; }

    void toggle_mute(int c);
    bool is_muted(int c) const { return chn_[c].mute; }

    const PerfStats& perf() const { return perf_; }
    void reset_peak_perf() { perf_.peak_rasterlines = 0; }

    // Filter global state
    uint16_t filter_cutoff() const { return flt_cutoff_; }
    uint8_t  filter_ctrl() const { return flt_ctrl_; }
    uint8_t  filter_type() const { return flt_type_; }
    uint8_t  master_vol() const { return master_vol_; }
    void     set_filter_cutoff(uint16_t cut) { flt_cutoff_ = cut & 0x07FF; }
    void     set_filter_res(uint8_t res) { flt_ctrl_ = static_cast<uint8_t>((flt_ctrl_ & 0x0F) | ((res & 0x0F) << 4)); }
    void     set_filter_type(uint8_t mode) { flt_type_ = static_cast<uint8_t>((mode & 0x07) << 4); }
    void     toggle_filter_channel(int c) { if (c >= 0 && c < 3) flt_ctrl_ ^= static_cast<uint8_t>(1u << c); }

    // Built-in LUT helpers
    static uint16_t note_freq(int note, bool ntsc);
    static const char* note_name(uint8_t note);
    static const char* arp_preset_name(uint8_t preset);
    static const char* scale_name(uint8_t scale);
    static const char* filter_curve_name(uint8_t curve);
    static const char* pw_lfo_name(uint8_t shape);
    static const char* filter_mode_name(uint8_t mode);
    static const char* hr_mode_name(uint8_t mode);

    // Build a punchy demo song showcasing sharp HR, multispeed, smart filter/arp/pulse
    static void load_demo_song(Song& s);

private:
    void reset_runtime();
    void fetch_row(int c);
    void trigger_note(int c, uint8_t note, uint8_t instr_num);
    void run_tables(int c, int& est_cycles);
    void run_smart_mods(int c, int& est_cycles);
    void run_pattern_fx(int c, int& est_cycles);
    void commit_shadow(int& est_cycles);
    uint8_t apply_scale_lock(uint8_t note, uint8_t scale, uint8_t root) const;

    Song* song_ = nullptr;
    ChannelState chn_[MAX_CHN];
    SidShadow shadow_;
    PerfStats perf_;

    bool playing_ = false;
    bool patt_loop_ = false;
    int  subsong_ = 0;
    int  loop_patt_ = 0;
    int  subtick_in_frame_ = 0;

    // Global filter & mixer state
    uint16_t flt_cutoff_ = 0x0400; // 11-bit (0..2047)
    uint8_t  flt_ctrl_   = 0x00;   // bits 7..4 = resonance, bits 2..0 = routing
    uint8_t  flt_type_   = 0x10;   // 0x10=LP, 0x20=BP, 0x40=HP
    uint8_t  master_vol_ = 0x0F;
    uint8_t  flt_ptr_    = 0;
    uint8_t  flt_time_   = 0;
    uint8_t  flt_owner_  = 0;      // voice index driving smart filter envelope
    int16_t  smart_flt_offset_ = 0;
    uint8_t  funktempo_[2] = {6, 6};
    bool     use_funk_ = false;
    uint8_t  funk_idx_ = 0;
};

} // namespace st64
