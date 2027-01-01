#pragma once
#include "st64_player.h"
#include <SDL2/SDL.h>
#include <mutex>
#include <atomic>

// Forward declare reSID::SID to keep headers clean
class SID;

namespace st64 {

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    bool init(Player* player, int sample_rate = 44100);
    void shutdown();

    void set_sid_model(int model); // 0 = MOS6581, 1 = MOS8580
    void set_ntsc(bool ntsc);
    void set_multiplier(int mult); // 1, 2, 4, 8
    void set_interpolate(bool enabled);

    int sample_rate() const { return sample_rate_; }
    bool is_open() const { return device_ != 0; }
    std::mutex& mutex() { return mutex_; }

    // Simple oscilloscope ring buffer for optional live visualization
    static constexpr int SCOPE_SIZE = 256;
    const int16_t* scope_buffer() const { return scope_; }

private:
    static void sdl_callback(void* userdata, Uint8* stream, int len);
    void render(int16_t* out, int frames);
    void reconfigure_sid();

    Player* player_ = nullptr;
    SID*    sid_    = nullptr;
    SDL_AudioDeviceID device_ = 0;

    int  sample_rate_ = 44100;
    int  sid_model_   = 1;     // default 8580
    bool ntsc_        = false; // default PAL
    int  multiplier_  = 1;     // default 1x (50Hz PAL / 60Hz NTSC)
    bool interpolate_ = true;

    double cycles_per_tick_   = 0.0;
    double cycles_until_tick_ = 0.0;
    int    sub_slice_         = 0; // 0 = full tick, 1..3 = intra-tick drum/WTBL oversampling slices

    std::mutex mutex_;
    int16_t scope_[SCOPE_SIZE] = {};
    int     scope_pos_ = 0;
};

} // namespace st64
