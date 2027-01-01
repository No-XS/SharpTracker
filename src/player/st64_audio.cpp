#include "st64_audio.h"
#include "../resid/sid.h"
#include <algorithm>
#include <cstring>

namespace st64 {

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() {
    shutdown();
}

void AudioEngine::reconfigure_sid() {
    if (!sid_) return;
    double clock = ntsc_ ? NTSC_CLOCK : PAL_CLOCK;
    int base_hz = ntsc_ ? NTSC_FRAMERATE : PAL_FRAMERATE;
    int mult = (multiplier_ > 0) ? multiplier_ : 1;
    cycles_per_tick_ = clock / static_cast<double>(base_hz * mult);

    sid_->set_chip_model(sid_model_ == 0 ? MOS6581 : MOS8580);
    sid_->set_sampling_parameters(
        clock,
        interpolate_ ? SAMPLE_INTERPOLATE : SAMPLE_FAST,
        static_cast<double>(sample_rate_)
    );
}

bool AudioEngine::init(Player* player, int sample_rate) {
    player_ = player;
    sample_rate_ = sample_rate;

    sid_ = new SID();
    sid_->reset();
    reconfigure_sid();

    // Always enable all 3 voices + filter
    sid_->enable_filter(true);
    sid_->enable_external_filter(true);

    SDL_AudioSpec want{};
    SDL_AudioSpec have{};
    want.freq = sample_rate_;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = AudioEngine::sdl_callback;
    want.userdata = this;

    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!device_) {
        return false;
    }
    sample_rate_ = have.freq;
    reconfigure_sid();
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void AudioEngine::shutdown() {
    if (device_) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
    }
    delete sid_;
    sid_ = nullptr;
}

void AudioEngine::set_sid_model(int model) {
    std::lock_guard<std::mutex> lock(mutex_);
    sid_model_ = (model == 0) ? 0 : 1;
    reconfigure_sid();
}

void AudioEngine::set_ntsc(bool ntsc) {
    std::lock_guard<std::mutex> lock(mutex_);
    ntsc_ = ntsc;
    reconfigure_sid();
}

void AudioEngine::set_multiplier(int mult) {
    std::lock_guard<std::mutex> lock(mutex_);
    multiplier_ = std::clamp(mult, 1, 8);
    reconfigure_sid();
}

void AudioEngine::set_interpolate(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    interpolate_ = enabled;
    reconfigure_sid();
}

void AudioEngine::sdl_callback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<AudioEngine*>(userdata);
    int frames = len / static_cast<int>(sizeof(int16_t));
    self->render(reinterpret_cast<int16_t*>(stream), frames);
}

void AudioEngine::render(int16_t* out, int frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!sid_ || !player_) {
        std::memset(out, 0, frames * sizeof(int16_t));
        return;
    }

    int written = 0;
    double slice_cycles = cycles_per_tick_ * 0.25; // 4 slices per song tick for per-instrument 2x/4x drums!
    while (written < frames) {
        if (cycles_until_tick_ <= 0.0) {
            uint8_t old_regs[25];
            std::memcpy(old_regs, player_->shadow().prev, 25);

            bool updated = false;
            if (sub_slice_ == 0) {
                player_->tick();
                updated = true;
            }

            if (updated) {
                // Commit only changed registers in crisp C64 hardware order per voice:
                // AD ($05) -> SR ($06) -> FREQ ($00-$01) -> PW ($02-$03) -> CTRL/GATE ($04) LAST!
                static const int kVoiceOrder[7] = { 5, 6, 0, 1, 2, 3, 4 };
                const SidShadow& sh = player_->shadow();
                for (int c = 0; c < MAX_CHN; ++c) {
                    int base = c * 7;
                    for (int i = 0; i < 7; ++i) {
                        int r = base + kVoiceOrder[i];
                        if (sh.regs[r] != old_regs[r]) {
                            sid_->write(static_cast<reg8>(r), sh.regs[r]);
                        }
                    }
                }
                for (int r = 21; r < 25; ++r) {
                    if (sh.regs[r] != old_regs[r]) {
                        sid_->write(static_cast<reg8>(r), sh.regs[r]);
                    }
                }
            }

            sub_slice_ = (sub_slice_ + 1) & 3;
            cycles_until_tick_ += slice_cycles;
        }

        // Clock reSID up to the next player subtick boundary
        cycle_count delta_t = static_cast<cycle_count>(std::max(1.0, cycles_until_tick_));
        if (delta_t > 20000) delta_t = 20000;
        cycle_count consumed = delta_t;
        int got = sid_->clock(delta_t, out + written, frames - written);
        consumed -= delta_t;
        cycles_until_tick_ -= static_cast<double>(consumed);
        written += got;
        if (got == 0 && delta_t > 0) {
            // Safety guard if resample filter needs a tiny extra push
            cycles_until_tick_ -= 64.0;
        }
    }

    // Update live oscilloscope ring buffer
    for (int i = 0; i < frames; i += 4) {
        scope_[scope_pos_] = out[i];
        scope_pos_ = (scope_pos_ + 1) & (SCOPE_SIZE - 1);
    }
}

} // namespace st64
