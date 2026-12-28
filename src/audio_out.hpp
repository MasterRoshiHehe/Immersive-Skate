// vise-skate: Skate 3's own sounds through our own Windows audio output (2026-12-08). Not GTA's mixer.
// Design and status: code/brain/world/skate/PORT.md section 12 ("Audio").
//
// The runtime (SkateVRuntime.dll, ABI 8 audio block, skatev_runtime.h) renders Skate 3's AEMS voices on its own thread
// into three mono 48 kHz float rings (board, body, speed bed). Protocol, as SK8V's host (host/src/gta_audio.cpp):
//   1. once after sv_create: sv_audio_configure(rt, {48000, cache dir, master gain})  (start(), plugin entry)
//   2. pause edges: sv_audio_set_paused(rt, 0/1)  (feeder thread only: one writer, as SK8V)
//   3. one consumer thread pulls each emitter at the real-time rate: sv_audio_emitters + sv_audio_pull
// Our consumer is a feeder thread (no natives on it) that mixes the three emitters to stereo and plays them through
// WASAPI shared mode (event driven, the device's float mix format, linear resampler from 48 kHz; or 48 kHz stereo
// with AUTOCONVERTPCM), falling back to XAudio2 2.9 (XAudio2_9.dll). Board and body are panned from their position
// relative to the runtime's camera; the speed bed is centred and slightly widened.
//
// The tick detects pause / loading / fades (natives + the larp handbook's pause bytes) and publishes them, the camera
// and the skating state atomically; the feeder fades out, then pauses the runtime. Feeder log lines are queued and
// written by the tick (vise.log only from plugin threads that already log: init, tick, shutdown).
#pragma once
// (Its pause reading is also used by the legend overlay, hud_overlay.cpp, through game_paused().)

#include <vise.hpp>

#include <skatev_runtime.h>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <string>

namespace audio_out {

// Plugin entry (no natives), after load_runtime: reads the [skate] audio* keys, resolves the runtime's audio exports,
// calls sv_audio_configure and starts the feeder thread (the output device opens on first use). `rt` null (layer
// mode, no runtime) = audio off, logged. `bin_dir` resolves a relative audio_cache.
void start(const vise_host_api_v1* host, const std::wstring& ini_path, const std::wstring& bin_dir, HMODULE rt_mod,
           void* rt);

// Every tick. `skating`: skate state ACTIVE; `rt_live`: the runtime is created and has not faulted (false stops all
// runtime calls from the feeder); `out`: the runtime output while skating (camera for the pan), else nullptr.
// `away`: she is not on the board, so it is heard from where it is (carry_core.hpp).
struct Away {
    bool on = false;
    bool body = true;                    // her own sounds: false while Leonida walks her and Skate's skater only waits
    bool cam = false;                    // the listener below; false = the runtime's camera
    float x = 0, y = 0, z = 0, yaw = 0;  // yaw radians, Leonida heading
    bool hers = false;                   // while force_pull_heard(): where she is, and the camera with its yaw
    float her[3] = {}, ear[4] = {};
};
void tick(bool skating, bool rt_live, const SvOutput* out, const Away& away);

// Tick only: the pop of an ollie from the board, its crack `in_ms` from now (pop_core.hpp; ini kick_pop = level, 0 = off).
void pop(uint32_t in_ms);

// Tick only: the force pull begins; plays skate\sounds\force_pull.wav from where she is (ini pull_sound = level, 0 = off).
void force_pull();
bool force_pull_heard();

// Any thread: she wears ear plugs or headphones, so Skate's sounds are muffled as the game's own are (muffle_core.hpp;
// ini audio_muffle = the level then, 0 = never; audio_muffle_hz = above this is cut).
void set_muffled(bool worn);

// Menu toggle "Audio: Skate 3 sounds (on/off)": only sets an atomic; the tick logs the change.
void VISE_CALL menu_toggle(void* user, int32_t enabled);
bool enabled();

// 0.7.0 (legend), tick only, after tick(): the game is paused / loading / faded (the same signals as the audio pause;
// reuses this tick's reading when tick() made one, else reads them now: 3 natives + 4 guarded byte reads).
bool game_paused();
bool user_menu();

// Plugin unload (no natives): stops the feeder (it releases the device on its own thread). Call before sv_destroy.
void shutdown();

}  // namespace audio_out
