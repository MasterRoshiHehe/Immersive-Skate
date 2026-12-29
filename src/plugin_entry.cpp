// vise-skate.asi -- EXPERIMENTAL GTA VI host layer for SK8V's skate runtime (GTA VI Xbox 1.0.2.1 under larp,
// VISE ABI 1.1). 0.5.0-exp (2026-12-08: + session-marker tile / teleport follow (marker.cpp), marker hint + skate
// list menu + skate park teleport (skate_ui.cpp); 0.4.0: walls / cars / peds).
// Design, cell layouts, test plan: code/brain/world/skate/PORT.md (section 14 for 0.5.0).
// 0.7.0-exp (2026-12-08, PORT.md section 17): d-pad legend overlay window (hud_overlay.cpp), LB + d-pad right =
// start / stop skating, LB + d-pad left = skate menu (raw pad, listen only on foot), GTA pad binding probe row.
// 0.7.1-exp (2026-12-08, PORT.md section 19): no hole under the skater (fine grid drops only the coarse cells it
// really covers, failed fine probes are not cached and are retried from the coarse heightfield, the probe reference
// is never a falling skater, pushes with nothing under the skater are fixed or skipped), fall-guard restart waits for
// a valid world under the spot, stale first outputs after a restart ignored; pose: the runtime skeleton is scaled by
// the entity scale (Jason 1.027, Lucia 0.942), twist unwrap / clamp, per-model pose_bind_<model>; debug row
// "Character report (logged)" -> plugins\skate\character_<model>.json.
// 0.7.2-exp (2026-12-08, PORT.md section 20): clothes / hats follow the skating pose: pose_mode=output writes Skate's
// locals into the player's anim output frame before the game's pose writer (later jobs of the frame, e.g. the
// attachment / fragment job 0x048AA870, read that frame, not S's records); a once-per-ride clothes diag logs which
// bones are rewritten after our write and which other skeletons are posed from the same anim output.
//
// 0.8.0-exp (2026-12-08, PORT.md section 21): FPS work. Pose path first (the user's A/B: Pose off = full FPS): no
// VirtualQuery in the pose hook (cached ranges), no shared atomic per writer call of other peds, resolve cached
// (engine calls once a second), no per-tick allocation, QPC timing of the hook and the pose tick; anim output injection
// per channel with refusal categories (the sibling skeleton plans were deleted 2026-12-10, review S9). "Skate: debug"
// rows: Perf profile (one line per second), A/B switches (legend window, wall rays,
// fine probes, rails, cars/peds, runtime verbose log, pose hook pass-through, pose publish), push throttle
// (hash + push_min_ms), the legend window exists only while shown, bake area cache (world_bake.cpp), collision debug
// view, board in hand (board.cpp).
//
// SK8V (github becaring/SK8V, Apache-2.0) is a GTA V mod: a C++ host drives a Rust runtime (SkateVRuntime.dll,
// Skate 3's engine re-written in Rust) through a C ABI (code/SK8V/host/include/skatev_runtime.h, ABI 8). This
// plugin is the GTA VI host: it loads the same runtime and feeds it what GTA VI can give.
//
// "Layer mode" (vise-skate.ini data_root empty): the DLL is loaded and its ABI checked, but sv_create is never
// called (no converted Skate 3 data yet). Everything around the simulation works and is testable:
//   1. ground sampler: a heightfield from MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD probes, spread over ticks,
//      triangulated into SvHostTri for the runtime's sv_set_host_world (gta6-port branch of SK8V);
//   2. pad: larp's SDL3 gamepads read through SDL3's exported getters (no hook), XInput as fallback, packed as
//      SK8V's SvPad (XInput layout);
//   3. player hold: freeze + collision/gravity/ragdoll off, restored on release, read back;
//   4. control suppression: PAD::DISABLE_CONTROL_ACTION with INPUT_* joaat hashes;
//   5. camera (ini, off): CREATE_CAMERA / SET_CAM_COORD / SET_CAM_ROT / RENDER_SCRIPT_CAMS, radians;
//   6. runtime driver: sv_step / sv_get_output each tick while skating (needs data_root), ped placed from the
//      output (degrees -> radians);
//   7. VISE Menu page "Skate";
//   8. body pose stage A (0.2.0): "Skeleton probe (logged)" resolves the player's skeleton (skeleton.cpp: ped
//      resolver + ped vtable +0xA8, both signature-checked, SEH), validates it against the bone natives and dumps it
//      to bin\plugins\skate\skeleton_<model>.json; "Pose write test" rotates one bone's pose records from the tick and
//      reads back whether the game overwrites them (0.2.1: follows the buffer when it moves). Stage A2 (0.2.1):
//      "Find pose writer" = hardware write watch (debug registers, VEH; skeleton.cpp) on those records and S+0.
//      Layout: code/brain/character/notes/ped-skeleton.md.
//
// Rules (CLAUDE.md): natives only in the tick; menu callbacks only set atomics; no WAIT / Sleep / fibers; engine
// (RVA) calls only in skeleton.cpp (build + signature checks, SEH, off on the first fault); runtime calls are
// SEH-guarded and switch the runtime off on a fault;
// every action logs what it did and reads the result back.

#include "ride_rates.hpp"
#include "ride_replay.hpp"
#include "photo_guard.hpp"
#include <vise.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>
#include <Xinput.h>

#include <skatev_runtime.h>

#include "audio_out.hpp"  // 2026-12-08: Skate 3 sounds through our own WASAPI / XAudio2 output
#include "board.hpp"
#include "fall_guard_core.hpp"  // 2026-12-11: the fall guard's per-tick decision (tests/fall_guard_test.cpp)
#include "camera.hpp"    // 2026-12-08: skate camera (runtime / host chase)
#include "cardio.hpp"
#include "camera_rows.hpp"
#include "gates.hpp"
#include "litter.hpp"
#include "carry_core.hpp"
#include "jump_core.hpp"
#include "hold_core.hpp"
#include "step_off_core.hpp"
#include "fall_core.hpp"
#include "push_core.hpp"
#include "rhythm_core.hpp"
#include "view_core.hpp"
#include "effort_core.hpp"
#include "ground_core.hpp"
#include "board_tracks_core.hpp"
#include "weather_core.hpp"
#include "skater_setup.hpp"
#include "floor_gaps.hpp"
#include "start_blend.hpp"
#include "stow_core.hpp"
#include "controls.hpp"  // 2026-12-08: control suppression set
#include "skeleton.hpp"
#include "auto_coll.hpp"  // 2026-12-09 auto collision switch
#include "pose.hpp"  // stage B: runtime pose -> skeleton through the post-writer hook
#include "world_dynamic.hpp"  // 0.4.0: cars / peds as dynamic bodies
#include "reactions.hpp"      // 2026-12-09 reactions: ped ragdoll / car pushes + ragdoll helpers for the bail handoff
#include "world_walls.hpp"    // 0.4.0: wall quads added to the host world
#include "world_fine.hpp"     // 0.6.0: fine local heightfield (stairs, curbs, ramps)
#include "world_rails.hpp"    // 2026-12-08: skate park rails as thin boxes (PORT.md section 18)
#include "world_edges.hpp"    // 2026-12-09 automesh: second-pass skatable edges
#include "marker.hpp"         // 0.5.0: session-marker tile + teleport follow
#include "cloth.hpp"          // 0.8.8 (2026-12-09): clothes / hat diag, prop hide (PORT.md section 29)
#include "secmo.hpp"          // 2026-12-09 anim-review: secondary-motion stage diag (read-only)
#include "ainj.hpp"           // 2026-12-09 anim-inject: placement vs the anim batch (diag, hook / matrix placement)
#include "garments.hpp"       // 2026-12-09 garments: cloth job feed, garm_diag
#include "bonewatch.hpp"      // 2026-12-09 bone watch: hardware watchpoints on a garment bone (debug row)
#include "skate_ui.hpp"       // 0.5.0: marker hint, LB + d-pad list menu, skate park teleport
#include "teleports.hpp"      // 2026-12-10 (user): saved teleports
#include "hud_overlay.hpp"    // 0.7.0: d-pad legend window
#include "quickmenu.hpp"      // 2026-12-09 quickmenu: hold-LB quick menu + boosts
#include "pad_menu.hpp"       // 2026-12-09 padmenu: the gamepad card (LB held: pages, d-pad / A / B)
#include "hold_menu.hpp"
#include "ride_phone.hpp"
#include "ears.hpp"
#include "trick_hud.hpp"      // 2026-12-08: Skate 3 trick display (notes/2026-12-08-trick-display.md)
#include "waypoint.hpp"
#include "perf.hpp"           // 0.8.0: FPS profile
#include "world_bake.hpp"     // 0.8.0: baked area cache
#include "world_cache.hpp"    // 2026-12-09 worldcache: exact map collision tiles (PORT.md section 44)
#include "log_panel.hpp"      // 2026-12-08: in-game log panel (PORT.md section 25)
#include "aim_mark.hpp"       // 2026-12-09 dynobj: Review page aim cursor + mark as solid
#include "shape_lines_core.hpp"  // 2026-12-09 (user): skater / board collision wireframes
#include "bake_tool.hpp"      // 2026-12-08: aimed / detail / marks bake tooling + panel (PORT.md section 23)
#include "bake_clean.hpp"     // 0.8.5: bake-time bad-triangle drop + cell file cleanup (PORT.md section 27)
#include "collision_view.hpp" // 0.8.5: collision view selection / projection on the overlay thread (section 27)
#include "transition.hpp"     // 2026-12-09 transition: start / stop timing (PORT.md section 33)
#include "object_rails.hpp"   // 2026-12-09 rail-editor: user-authored rails / collision per world object
#include "forge.hpp"          // 2026-12-09 forge: the park editor (notes/2026-12-09-park-editor.md)
#include "ramps.hpp"          // 2026-12-09 ramps: placeable ramps / ledges / rails (notes/2026-12-09-ramps.md)
#include "skate_data.hpp"     // 2026-12-09 runtime-data: thumbnails / ramp models / park rails read from data_dir
#include "test_bridge.hpp"    // 2026-12-10 test bridge: local pipe for test tools (ini test_bridge=1, default off)
#include "test_bridge_core.hpp"
#include "stats.hpp"          // 2026-12-11 live stats: one record a second for tools/debug-view

#include <algorithm>
#include <atomic>
#include <cctype>  // 2026-12-09 vehicle-ragdoll: std::tolower (ini bail_handoff_on)
#include <cmath>
#include <format>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <tuple>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kVersion = "0.15.1-chain59";  // 0.15.1 (2026-12-19): board deck collision on by default while skating (deck_coll_skating=1; toggle stays in the ini and controls). // 0.15.0 (2026-12-19): instant replay, free-flight park editing, ride tuning (PR #3, geneticd), keybind conflict fixes, Skate 3 park pieces generated at setup from your own Skate 3 copy (8 pieces). // 0.14.0 (2026-12-14): X jump boost without a grab, 30 s air-time backstop (no 5 s reset), boosts in the air and on rails (60 m/s cap), Speed / Jump boost rows in Settings, fall guard ignores falls with ground below, bridge sites (drawbridges always world collision, remembered pose), long bridge leaves keep the rider; needs bridges.tsv from the setup's world data. // 0.13.1 (2026-12-14): skate menu drawn only while LB is held and remembers its page, bowl coping edge fix, audio survives a pause. // 0.13.0 (2026-12-11): hybrid collision default (live map + world-cache tiles), props cover, forgiving falls, jump boost 25, new LB key list, bridge fixes. // 0.12.1 (2026-12-11): board deck collision off by default while skating. // 0.12.0 (2026-12-11): wipeout modes (normal / forgiving / off), floor pushes at once + 3 s throttle, phone blocked on LB, movers, VISE 0.4.0 hot-reload paths. // 0.11.0 (2026-12-10): gun mode, NPC body-part contact + rumble, collision rows, prop shape decoder fix. // 0.10.1 (2026-12-10): body collision auto, LB card latch, board back on the rack archetype, first stable release. // 0.10.0 (2026-12-09 overnight): vehicle-only ragdoll, hold-LB quick menu + boosts, anim-review bone-count fix + placement modes, rail editor (object rails), ramps, edges pass 2 (off), gameplay-cam sync (PORT.md sections 37-43). // 0.9.1 (2026-12-09): board-in-hand lifecycle start / put-away, bail remount fix, transition costs (PORT.md section 35). // 0.9.0 (2026-12-09): hit reactions (reactions.cpp) + bail handoff to Leonida ragdoll (PORT.md section 32). // 0.8.8 (2026-12-09): garment re-anchoring per limb, cloth diag, prop hide (PORT.md section 29). // 2026-12-09: phone blocked while skating + 2 s after (d-pad up). // 0.8.7 (2026-12-09): lip rails not carved under (bowl lip bumps; PORT.md 28b). // 0.8.6 (2026-12-08): hide park rails (rails editor; PORT.md section 28). // 0.8.5 (2026-12-08): bake cleanup, collision view rework + layer toggles (PORT.md section 27).  // 0.8.4 (2026-12-08): bake\prebake\ cells from the decoded .zbn collision (PORT.md section 26). // 0.8.2 (2026-12-08): rail clearance, radio bake rows, custom rails (PORT.md section 24)
constexpr float kPi = 3.14159265358979f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

// ---------------------------------------------------------------------------------------------------------------
// natives (GTA VI 1.0.2.1). Cell layouts and evidence: code/brain/world/skate/PORT.md section 3.
// h = 16-byte handle (2 cells), v3 = packed vector (2 cells), ptr = pointer cell.
// ---------------------------------------------------------------------------------------------------------------
namespace nh {
constexpr uint64_t PLAYER_PED_ID = 0x6471F11FF69D8A77ull;                  // -> h
constexpr uint64_t GET_ENTITY_COORDS = 0x6C660BB25792A0F9ull;              // h, b -> v3
constexpr uint64_t GET_ENTITY_HEADING = 0x91D0AAF83DCF226Aull;             // h -> f32 (radians)
constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET = 0x53E25C7ADC65CCAEull;    // h, v3, b, b, b, f32 ->
constexpr uint64_t SET_ENTITY_HEADING = 0xBA3B9AE430D463F9ull;             // h, f32 (radians) ->
constexpr uint64_t FREEZE_ENTITY_POSITION = 0x294E68AB82610485ull;         // h, b ->
constexpr uint64_t IS_ENTITY_FROZEN = 0xA848BFF0F7C2B682ull;               // h -> b (_IS_ENTITY_FROZEN)
constexpr uint64_t SET_ENTITY_COLLISION = 0xF6BAC47309907DF6ull;           // h, b, b, b ->
constexpr uint64_t GET_ENTITY_COLLISION_DISABLED = 0xF0BA562555D0522Cull;  // h -> b
constexpr uint64_t SET_ENTITY_HAS_GRAVITY = 0x5EF7C058F31248D7ull;         // h, b ->
constexpr uint64_t SET_PED_CAN_RAGDOLL = 0xA95AB1D54ED7C88Full;            // h, b ->
constexpr uint64_t DOES_ENTITY_EXIST = 0xD1F0E9882BD42914ull;              // h -> b
constexpr uint64_t IS_ENTITY_DEAD = 0x18AFB44582A4E077ull;                 // h -> b
constexpr uint64_t IS_PED_DEAD_OR_DYING = 0x7736AFC7CCE82124ull;           // h, b -> b
constexpr uint64_t IS_PED_IN_ANY_VEHICLE = 0xE2DA35F466854298ull;          // h, b, b, b -> b
constexpr uint64_t IS_PED_ON_FOOT = 0x4C80A64DFE011982ull;                 // h -> b
constexpr uint64_t GET_FRAME_TIME = 0xEB31C3C7A18DFDD6ull;                 // -> f32
constexpr uint64_t GET_GROUND_Z_AND_NORMAL = 0x9CE61954D5D63565ull;        // v3, ptr f32, ptr v3 -> b
constexpr uint64_t GET_GROUND_Z_AND_MATERIAL = 0x004F7197441A49C1ull;      // v3, i32 kinds, i32 not these, ptr f32, ptr u32, ptr u32 -> b
constexpr uint64_t DISABLE_CONTROL_ACTION = 0xF863094301664992ull;         // i32 pad, u32 action hash, b ->
constexpr uint64_t IS_CONTROL_PRESSED = 0x6A8DA5B50C5DE432ull;             // i32 pad, u32 action hash -> b
constexpr uint64_t CREATE_CAMERA = 0x15B993B9A8320786ull;                  // u32 cam hash, b -> i32
constexpr uint64_t SET_CAM_COORD = 0x611B6219061182BEull;                  // i32, v3, b ->
constexpr uint64_t SET_CAM_ROT = 0xF52878E69C20597Eull;                    // i32, v3 (radians), i32 order, b ->
constexpr uint64_t SET_CAM_FOV = 0x77262BD6D89991A6ull;                    // i32, f32 ->
constexpr uint64_t SET_CAM_ACTIVE = 0x9EC7FF3778D6A435ull;                 // i32, b ->
constexpr uint64_t RENDER_SCRIPT_CAMS = 0x1B6BD1B0CCD7EE98ull;             // b, b, i32, b, b, i32 ->
constexpr uint64_t DESTROY_CAM = 0x2802AEBAB1981F49ull;                    // i32, b ->
// body pose stage A (natives-verified-1.0.2.1.md / re-shards sweep: layouts corroborated)
constexpr uint64_t GET_ENTITY_MODEL = 0x6DEF2C9A2589560Cull;               // h -> u64 (64-bit model key)
// 0.7.1: ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND (RVA 0x03C09FB0); the scripts call it (entity, 1) -> f32
constexpr uint64_t GET_ENTITY_HEIGHT_ABOVE_GROUND = 0x5F709C16F2C4A451ull;
constexpr uint64_t GET_PED_BONE_COORDS = 0xBF1794B1E83F8039ull;            // h, i32 bone key, v3 offset -> v3
constexpr uint64_t GET_PED_BONE_INDEX = 0x41A551CEC0BD72F7ull;             // h, i32 bone key -> i32
constexpr uint64_t GET_WORLD_POSITION_OF_ENTITY_BONE = 0xCB97E35A7D305AF1ull;  // h, i32 bone index -> v3
constexpr uint64_t GET_ENTITY_BONE_INDEX_BY_NAME = 0x3893EDB145357016ull;  // h, i32 bone key (hash) -> i32
}  // namespace nh

constexpr uint32_t kCamDefaultScripted = 0x019286A9u;  // joaat("DEFAULT_SCRIPTED_CAMERA"), the scripts' camera
constexpr int32_t kPad0 = 0;

constexpr uint32_t joaat(const char* s) noexcept {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
static_assert(joaat("INPUT_ENTER") == 0xCEFD9220u, "control hashes are joaat of INPUT_* names");
static_assert(joaat("DEFAULT_SCRIPTED_CAMERA") == kCamDefaultScripted, "camera hash");
constexpr uint32_t kInputLookLR = joaat("INPUT_LOOK_LR");
constexpr uint32_t kInputLookUD = joaat("INPUT_LOOK_UD");

// ---------------------------------------------------------------------------------------------------------------
// ini
// ---------------------------------------------------------------------------------------------------------------

std::wstring module_dir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&module_dir), &self);
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(self, buf, MAX_PATH);
    std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    std::wstring dir = slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
    // VISE 0.4.0 hot reload runs a shadow copy from plugins\.vise-hot\: our files live one level up.
    const size_t s2 = dir.find_last_of(L"\\/");
    if (s2 != std::wstring::npos && _wcsicmp(dir.c_str() + s2 + 1, L".vise-hot") == 0) dir.resize(s2);
    return dir;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    w.resize(wcslen(w.c_str()));
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    s.resize(strlen(s.c_str()));
    return s;
}

std::string ini_str(const std::wstring& path, const char* key, const char* def) {
    std::vector<wchar_t> buf(8192, 0);
    GetPrivateProfileStringW(L"skate", widen(key).c_str(), widen(def).c_str(), buf.data(),
                             static_cast<DWORD>(buf.size()), path.c_str());
    return narrow(buf.data());
}

double ini_num(const std::wstring& path, const char* key, double def) {
    char d[64];
    std::snprintf(d, sizeof(d), "%.9g", def);
    const std::string s = ini_str(path, key, d);
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() || !std::isfinite(v) ? def : v;
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ',') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else if (c != ' ' && c != '\t') {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Relative paths are relative to the VISE folder (vise_core.dll's folder, the parent of plugins\).
std::wstring resolve_path(const std::wstring& bin, const std::string& p) {
    if (p.empty()) return {};
    std::wstring w = widen(p);
    const bool absolute = (w.size() > 1 && w[1] == L':') || (w.size() > 1 && w[0] == L'\\' && w[1] == L'\\');
    return absolute ? w : bin + L"\\" + w;
}

struct Config {
    bool enabled = true;
    bool lifecycle = true;  // 2026-12-09 lifecycle: ini lifecycle (1 = start off the board, board in hand; 0 = as before)
    int goto_hold_ms = 1200;  // 2026-12-09: synthetic LB + up hold fed to the runtime on a tap (go to marker)
    std::wstring runtime_dll, data_root, world_cache, runtime_log;
    uint32_t presentation_flags = 1;
    int gun_damage = 40, gun_interval_ms = 160, gun_reload_ms = 1500;  // 2026-12-10 (user): gun mode script shots
    bool gun_upper_gta = true;  // 2026-12-10 experiment: GTA arms / head + forced aim while aiming
    bool gun_native_fire = true;  // 2026-12-10: _SHOOT_TRIGGER_AT_COORDS (the gun's own fire) instead of script bullets
    bool gun_force_aim = true;      // 2026-12-10 experiment: _SET_PED_FORCE_AIM(ped, 1) every tick while aiming
    int gun_free_controls = 0;      // 2026-12-10 experiment: GTA actions while aiming: 0 disabled, 1 all enabled, 2 alternate per aim (no effect seen 13:33)
    bool gun_matrix_place = true;   // 2026-12-10: move the ped by its matrix while aiming (the teleport natives end the gun task)
    float gun_face_max_deg = 110.0f; // 2026-12-10: while aiming the ped root turns toward the aim, at most this far from the board (0 = off)
    float gun_face_rate_dps = 540.0f; // how fast that root turn follows the aim, degrees per second
    bool gun_head_look = true;      // 2026-12-10: neck and head turn toward the aim while aiming
    int gun_spine_full = 1;         // 2026-12-10: SKEL_Spine<d> fully GTA's from this d while aiming (lower ones blend; 1 = waist)
    float gun_one_arm_deg = 120.0f; // 2026-12-10: aiming further than this from the board: one-arm aim (0 = always two)
    bool gun_drop_board = true;     // 2026-12-10: aiming while standing (board in hand) drops the board (Skate 3 drop)
    bool ped_heading_from_body = false;  // 2026-12-10: ped root faces the board nose (riding) / Skate's pelvis (walking); off: the first aim turned away from the camera
    // d-pad gestures (Skate 3 catalog 0..36; >= 37 off). SK8V defaults 23/7/24/22. Without them a d-pad press
    // while riding puts the runtime in ERROR ("CharacterGesture needs the actual skater gesture selections",
    // seen 2026-12-08) and every later start is refused.
    uint32_t gestures[4] = {23, 7, 24, 22};
    bool stop_steps_off = true;  // the user's stop on the board: step off first (step_off_core.hpp)
    bool dpad_gestures = false;  // 0: the d-pad alone never reaches Skate (LB + d-pad still does)
    float sampler_size = 96.0f, sampler_step = 1.5f, probe_up = 6.0f, max_cell_dz = 2.0f, recentre = 24.0f;
    uint32_t sampler_budget = 64;
    // 0.6.0 (2026-12-08): probes go outward ring by ring, each from its inward neighbour's ground + follow_up (the
    // surface continuous with the player, not the highest one: indoor stairs / decks / upper floors).
    bool sampler_follow = true;
    float follow_up = 2.5f;
    // 0.6.0 fall guard: skater below the ground (or falling with no ground in reach) -> respawn at the last safe spot
    bool fall_guard = true;
    float fall_depth = 2.5f, fall_s = 1.5f, safe_every_s = 0.5f;
    // 0.7.1: restart after a respawn only once the world under the spot is valid, waiting at most this long
    float restart_wait_s = 10.0f;
    // 0.7.1: right after ACTIVE, outputs whose skater is farther than this from the spawn point are ignored for
    // stale_output_ms (the old fall position, seen 2026-12-08)
    float stale_output_m = 4.0f;
    uint32_t stale_output_ms = 1500;
    bool auto_sample = true;
    float ped_z_offset = 1.0f;
    bool place_b[3] = {false, false, false};  // 2026-12-09: 2nd = the game's teleport overlap clear (deletes cars)
    bool suppress_controls = true;
    std::vector<uint32_t> controls;
    std::vector<std::string> control_names;
    std::string pad_source = "auto";
    bool camera = false;
    bool dt_wall = false;
    float aspect = 16.0f / 9.0f;
    // body pose stage A
    bool pose_test = true;
    std::string pose_test_bone = "SKEL_Head";
    std::string pose_test_block = "both";  // object | local | both
    float pose_test_degrees = 60.0f;
    float pose_test_seconds = 5.0f;
    // body pose stage A2: hardware write watch ("Find pose writer")
    int watch_hits = 200;
    int watch_ms = 2000;
};

// 2026-12-11: live_static_bounds=on: world-cache tile triangles (push kind 21) go out with material bit 31 so the
// runtime can leave them out where GTA's own loaded collision has floor (static_bounds.rs merge)
bool g_live_bounds_on = false;

Config load_config(const std::wstring& path, const std::wstring& bin, bool& found) {
    found = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    Config c;
    c.enabled = ini_num(path, "enabled", 1) != 0;
    c.lifecycle = ini_num(path, "lifecycle", 1) != 0;  // 2026-12-09 lifecycle
    c.runtime_dll = resolve_path(bin, ini_str(path, "runtime_dll", "plugins\\skate\\SkateVRuntime.dll"));
    c.data_root = resolve_path(bin, ini_str(path, "data_root", ""));
    c.world_cache = resolve_path(bin, ini_str(path, "world_cache", ""));
    c.runtime_log = resolve_path(bin, ini_str(path, "runtime_log", "plugins\\skate\\skatev-runtime.log"));
    c.presentation_flags = static_cast<uint32_t>(ini_num(path, "presentation_flags", 1));
    // 2026-12-11: the runtime's GTA VI StaticBounds reader (static_bounds.rs) reads its mode from the environment;
    // off (default) leaves the variable unset, as before
    if (const std::string lsb = ini_str(path, "live_static_bounds", "off"); lsb == "shadow" || lsb == "on") {
        SetEnvironmentVariableW(L"SKATEV_LIVE_STATIC_BOUNDS", lsb == "on" ? L"on" : L"shadow");
        g_live_bounds_on = lsb == "on";
    }
    // 2026-12-11: least seconds between two asked live-bounds rebuilds (static_bounds.rs rebuild_gap; empty = its 5)
    if (const std::string gap = ini_str(path, "live_rebuild_gap_s", ""); !gap.empty())
        SetEnvironmentVariableW(L"SKATEV_LIVE_REBUILD_GAP_S", std::wstring(gap.begin(), gap.end()).c_str());
    // 2026-12-11: props' / movers' shapes from GTA's memory (prop_shapes.rs; world_dynamic looks up
    // sv_note_prop_entity only when the variable is set)
    if (const std::string lps = ini_str(path, "live_prop_shapes", "off"); lps == "shadow" || lps == "on")
        SetEnvironmentVariableW(L"SKATEV_LIVE_PROP_SHAPES", lps == "on" ? L"on" : L"shadow");
    {
        const char* keys[4] = {"gesture_up", "gesture_down", "gesture_left", "gesture_right"};
        c.dpad_gestures = ini_num(path, "dpad_gestures", 0) != 0;
        c.stop_steps_off = ini_num(path, "stop_steps_off", 1) != 0;
        for (int i = 0; i < 4; ++i)
            c.gestures[i] = static_cast<uint32_t>(ini_num(path, keys[i], static_cast<int>(c.gestures[i])));
    }
    c.sampler_size = std::clamp(static_cast<float>(ini_num(path, "sampler_size", 96)), 8.0f, 512.0f);
    c.sampler_step = std::clamp(static_cast<float>(ini_num(path, "sampler_step", 1.5)), 0.25f, 16.0f);
    c.sampler_budget = static_cast<uint32_t>(std::clamp(ini_num(path, "sampler_budget", 64), 1.0, 4096.0));
    c.goto_hold_ms = std::clamp(static_cast<int>(ini_num(path, "goto_hold_ms", 1200)), 300, 3000);
    c.probe_up = std::clamp(static_cast<float>(ini_num(path, "sampler_probe_up", 6.0)), 0.5f, 500.0f);
    c.max_cell_dz = std::clamp(static_cast<float>(ini_num(path, "sampler_max_cell_dz", 2.0)), 0.05f, 100.0f);
    c.recentre = std::clamp(static_cast<float>(ini_num(path, "sampler_recentre", 24)), 2.0f, 256.0f);
    c.sampler_follow = ini_num(path, "sampler_follow", 1) != 0;
    c.follow_up = std::clamp(static_cast<float>(ini_num(path, "sampler_follow_up", 2.5)), 0.3f, 50.0f);
    c.fall_guard = ini_num(path, "fall_guard", 1) != 0;
    c.fall_depth = std::clamp(static_cast<float>(ini_num(path, "fall_guard_depth_m", 2.5)), 0.5f, 50.0f);
    c.fall_s = std::clamp(static_cast<float>(ini_num(path, "fall_guard_s", 1.5)), 0.3f, 30.0f);
    c.safe_every_s = std::clamp(static_cast<float>(ini_num(path, "fall_guard_safe_every_s", 0.5)), 0.1f, 10.0f);
    c.restart_wait_s = std::clamp(static_cast<float>(ini_num(path, "fall_guard_restart_wait_s", 10)), 1.0f, 120.0f);
    c.stale_output_m = std::clamp(static_cast<float>(ini_num(path, "stale_output_m", 4)), 0.5f, 1000.0f);
    c.stale_output_ms = static_cast<uint32_t>(std::clamp(ini_num(path, "stale_output_ms", 1500), 0.0, 10000.0));
    c.auto_sample = ini_num(path, "auto_sample", 1) != 0;
    autocoll::set(ini_num(path, "auto_collision", 0) != 0);  // 2026-12-09: live ground + walls in the push (user: off)
    {  // 2026-12-10 (user): per body skating / walking collision (auto_coll.hpp); old body_collision=auto|on|off fallback
        using namespace diagcoll;
        const std::string old = ini_str(path, "body_collision", "auto");
        const std::string bs = ini_str(path, "body_coll_skating", old == "on" || old == "off" ? old.c_str() : "cars");
        g_skate[kBody].store(bs == "on" ? kOn : bs == "off" ? kOff : kCars);
        g_walk[kBody].store(ini_num(path, "body_coll_walking", old == "off" ? 0 : 1) != 0);
        g_skate[kPed].store(ini_num(path, "ped_coll_skating", 0) != 0);
        g_walk[kPed].store(ini_num(path, "ped_coll_walking", 0) != 0);
        g_skate[kDeck].store(ini_num(path, "deck_coll_skating", 1) != 0);  // 2026-12-19 (user): on by default
        g_walk[kDeck].store(ini_num(path, "deck_coll_walking", 1) != 0);
        // 2026-12-10 (user): falling (bails, off-board air); missing key = the walking value (the old behaviour)
        g_fall[kBody].store(ini_num(path, "body_coll_falling", g_walk[kBody].load()) != 0);
        g_fall[kPed].store(ini_num(path, "ped_coll_falling", g_walk[kPed].load()) != 0);
        g_fall[kDeck].store(ini_num(path, "deck_coll_falling", g_walk[kDeck].load()) != 0);
    }
    camera::g_type.store(ini_str(path, "camera_type", "high") == "low" ? 0 : 1);  // 2026-12-10 (user)
    const auto foot=GetPrivateProfileIntW(L"Ride",L"Goofy",(c.presentation_flags>>3)&1,path.c_str());
    c.presentation_flags=(c.presentation_flags&~8u)|(foot?8u:0u);
    camera::g_goofy.store((c.presentation_flags >> 3) & 1);  // the runtime's first stance (create flag bit 3)
    c.gun_damage = std::clamp(static_cast<int>(ini_num(path, "gun_damage", 40)), 1, 1000);
    c.gun_interval_ms = std::clamp(static_cast<int>(ini_num(path, "gun_interval_ms", 160)), 30, 2000);
    c.gun_reload_ms = std::clamp(static_cast<int>(ini_num(path, "gun_reload_ms", 1500)), 0, 10000);
    c.gun_upper_gta = ini_num(path, "gun_upper_gta", 1) != 0;
    c.gun_native_fire = ini_num(path, "gun_native_fire", 1) != 0;
    c.gun_force_aim = ini_num(path, "gun_force_aim", 1) != 0;
    c.gun_free_controls = std::clamp(static_cast<int>(ini_num(path, "gun_free_controls", 0)), 0, 2);
    c.gun_matrix_place = ini_num(path, "gun_matrix_place", 1) != 0;
    c.gun_face_max_deg = std::clamp(static_cast<float>(ini_num(path, "gun_face_max_deg", 110)), 0.0f, 170.0f);
    c.gun_face_rate_dps = std::max(30.0f, static_cast<float>(ini_num(path, "gun_face_rate_dps", 540)));
    c.gun_head_look = ini_num(path, "gun_head_look", 1) != 0;
    c.gun_spine_full = std::clamp(static_cast<int>(ini_num(path, "gun_spine_full", 1)), 0, 9);
    c.gun_one_arm_deg = std::clamp(static_cast<float>(ini_num(path, "gun_one_arm_deg", 120)), 0.0f, 180.0f);
    c.gun_drop_board = ini_num(path, "gun_drop_board", 1) != 0;
    c.ped_heading_from_body = ini_num(path, "ped_heading_body", 0) != 0;

    c.ped_z_offset = std::clamp(static_cast<float>(ini_num(path, "ped_z_offset", 1.0)), -2.0f, 3.0f);
    const auto pb = split(ini_str(path, "place_bools", "0,0,0"));
    for (size_t i = 0; i < 3 && i < pb.size(); ++i) c.place_b[i] = std::strtol(pb[i].c_str(), nullptr, 0) != 0;
    c.suppress_controls = ini_num(path, "suppress_controls", 1) != 0;
    for (const auto& n : split(ini_str(path, "controls", "INPUT_MOVE_LR,INPUT_MOVE_UD,INPUT_SPRINT,INPUT_JUMP"))) {
        const bool hex = n.size() > 2 && n[0] == '0' && (n[1] == 'x' || n[1] == 'X');
        c.controls.push_back(hex ? static_cast<uint32_t>(std::strtoul(n.c_str(), nullptr, 16)) : joaat(n.c_str()));
        c.control_names.push_back(n);
    }
    c.pad_source = ini_str(path, "pad_source", "auto");
    c.camera = ini_num(path, "camera", 0) != 0;
    c.dt_wall = ini_str(path, "dt_source", "wall") != "frame";  // 2026-12-08: wall by default. VISE can tick several times per game frame, and GET_FRAME_TIME then counted the same frame 2-4x (Skate ran fast)
    c.aspect = std::clamp(static_cast<float>(ini_num(path, "aspect_ratio", 1.7778)), 0.5f, 5.0f);
    c.pose_test = ini_num(path, "pose_test", 0) != 0;
    c.pose_test_bone = ini_str(path, "pose_test_bone", "SKEL_Head");
    c.pose_test_block = ini_str(path, "pose_test_block", "both");
    c.pose_test_degrees = std::clamp(static_cast<float>(ini_num(path, "pose_test_degrees", 60)), -180.0f, 180.0f);
    c.pose_test_seconds = std::clamp(static_cast<float>(ini_num(path, "pose_test_seconds", 5)), 1.0f, 30.0f);
    c.watch_hits = std::clamp(static_cast<int>(ini_num(path, "watch_hits", 200)), 1, 512);
    c.watch_ms = std::clamp(static_cast<int>(ini_num(path, "watch_ms", 2000)), 200, 10000);
    return c;
}

// ---------------------------------------------------------------------------------------------------------------
// vise-menu extension ABI v1 (plugins/vise-menu/src/plugin_menu_registry.hpp), as vise-scenelab uses it
// ---------------------------------------------------------------------------------------------------------------

using menu_handle_t = uint64_t;
using menu_action_fn = void(VISE_CALL*)(void* user);
using menu_toggle_fn = void(VISE_CALL*)(void* user, int32_t enabled);
struct MenuExtV1 {
    uint32_t size;
    uint16_t abi_major;
    uint16_t abi_minor;
    vise_status_t(VISE_CALL* register_submenu)(const char*, const char*, const char*, menu_handle_t*);
    vise_status_t(VISE_CALL* unregister_submenu)(menu_handle_t);
    vise_status_t(VISE_CALL* register_action)(const char*, const char*, const char*, menu_action_fn, void*,
                                               menu_handle_t*);
    vise_status_t(VISE_CALL* register_toggle)(const char*, const char*, const char*, int32_t, menu_toggle_fn, void*,
                                               menu_handle_t*);
    vise_status_t(VISE_CALL* unregister_item)(menu_handle_t);
    vise_status_t(VISE_CALL* set_toggle_state)(menu_handle_t, int32_t);
    // ABI 1.1 (upstream v0.4.0): 1 while VISE Menu is open. Only present when ext->size covers it.
    int32_t(VISE_CALL* is_menu_open)(void);
};
// VISE Menu extension 1.2 appends these entries after the 1.1 table.
// Leave sizeof(MenuExtV1) intact for older menu-open checks.
struct RideMenuApi {
    MenuExtV1 base;
    using Number=void(VISE_CALL*)(void*,float);
    vise_status_t(VISE_CALL* register_int)(const char*,const char*,const char*,int32_t,int32_t,int32_t,int32_t,menu_toggle_fn,void*,menu_handle_t*);
    vise_status_t(VISE_CALL* register_float)(const char*,const char*,const char*,float,float,float,float,Number,void*,menu_handle_t*);
    vise_status_t(VISE_CALL* register_list)(const char*,const char*,const char*,const char* const*,uint32_t,int32_t,menu_toggle_fn,void*,menu_handle_t*);
    vise_status_t(VISE_CALL* register_header)(const char*,const char*,menu_handle_t*);
    vise_status_t(VISE_CALL* set_int)(menu_handle_t,int32_t);
    vise_status_t(VISE_CALL* set_float)(menu_handle_t,float);
    vise_status_t(VISE_CALL* set_list_index)(menu_handle_t,int32_t);
};
constexpr size_t kMenuExtV10Size = offsetof(MenuExtV1, is_menu_open);
using GetMenuExtFn = const MenuExtV1*(VISE_CALL*)(void);
constexpr const char* kPageId = "vise_skate";

enum Req : uint32_t {
    kRStatus = 1u << 0,
    kRHold = 1u << 3,
    kRRelease = 1u << 4,
    kRStart = 1u << 5,
    kRStop = 1u << 6,
    kRSkelProbe = 1u << 8,
    kRPoseTest = 1u << 9,
    kRWatch = 1u << 10,
    kRPoseHookTest = 1u << 11,
    kRWorldStats = 1u << 12,
    kRPark = 1u << 13,  // 0.5.0: Teleport: skate park
    kRCharReport = 1u << 15,  // 0.7.1: Character report (logged)
    kRBake = 1u << 16,        // 0.8.0: Bake this area
    kRBakeClear = 1u << 17,   // 0.8.0: Clear baked cells here
    kRForge = 1u << 18,       // 2026-12-09 forge: Park editor
    kRMenu = 1u << 19,        // 2026-12-11 menu-cleanup: VISE Menu "Open skate menu"
};

// ---------------------------------------------------------------------------------------------------------------
// SEH guard for calls into the runtime DLL (a fault switches the runtime off)
// ---------------------------------------------------------------------------------------------------------------

using Thunk = void (*)(void*);
bool seh_run(Thunk t, void* ctx) noexcept {
    __try {
        t(ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <class F>
bool guarded(F& f) noexcept {
    return seh_run([](void* p) { (*static_cast<F*>(p))(); }, &f);
}

// ---------------------------------------------------------------------------------------------------------------
// runtime bridge (SK8V runtime_bridge.cpp, reduced)
// ---------------------------------------------------------------------------------------------------------------

struct Runtime {
    int camera_sent = -1;
    HMODULE mod = nullptr;
    uint32_t abi = 0;
    SvCreateFn create = nullptr;
    SvDestroyFn destroy = nullptr;
    SvRequestActivateFn activate = nullptr;
    SvDeactivateFn deactivate = nullptr;
    SvStepFn step = nullptr;
    SvGetOutputFn output = nullptr, tick_output = nullptr;
    SvGetStatusTextFn status_text = nullptr;
    // optional
    SvSetHostWorldFn set_host_world = nullptr;
    SvLifecycleTrackFn track = nullptr;
    SvLifecycleEnterFn enter = nullptr;          // 2026-12-09 lifecycle: start off the board, board in hand
    SvLifecycleGetStateFn get_state = nullptr;   // 2026-12-09 lifecycle: phase / possession / Skate state
    SvGroundAtFn ground_at = nullptr;
    SvGetCollisionShapesFn collision_shapes = nullptr;  // 2026-12-09 (user): Debug "Show skater / board collision"
    void* rt = nullptr;  // sv_create handle (null in layer mode)
    bool faulted = false;
    std::string error;
    bool loaded() const { return mod && !error.size(); }
    bool live() const { return rt && !faulted; }
    uint32_t recoveries = 0;            // 0.8.3: recover_runtime count
    ULONGLONG start_pending_until = 0;  // 0.8.3: a start asked while the runtime (re)loads runs once it is READY
};

// ---------------------------------------------------------------------------------------------------------------
// pad: larp's SDL3 gamepads (exported getters, no hook), XInput fallback; SK8V's SvPad (XInput layout)
// ---------------------------------------------------------------------------------------------------------------

constexpr uint16_t kXDpadUp = 0x0001, kXDpadDown = 0x0002, kXDpadLeft = 0x0004, kXDpadRight = 0x0008,
                   kXStart = 0x0010, kXBack = 0x0020, kXLThumb = 0x0040, kXRThumb = 0x0080, kXLShoulder = 0x0100,
                   kXRShoulder = 0x0200, kXA = 0x1000, kXB = 0x2000, kXX = 0x4000, kXY = 0x8000;
// SDL3 SDL_GamepadButton -> XInput mask (SDL_gamepad.h order; vise-mnk sdl3_bridge.hpp has the same table).
constexpr uint16_t kSdlToX[15] = {kXA,      kXB,      kXX,         kXY,         kXBack,     0 /*guide*/, kXStart,
                                  kXLThumb, kXRThumb, kXLShoulder, kXRShoulder, kXDpadUp,   kXDpadDown,  kXDpadLeft,
                                  kXDpadRight};
constexpr uint32_t kSdlInitGamepad = 0x2000u;

struct PadReader {
    using WasInitFn = uint32_t(__cdecl*)(uint32_t);
    using GetGamepadsFn = uint32_t*(__cdecl*)(int*);
    using FreeFn = void(__cdecl*)(void*);
    using FromIdFn = void*(__cdecl*)(uint32_t);
    using OpenFn = void*(__cdecl*)(uint32_t);
    using AxisFn = int16_t(__cdecl*)(void*, int);
    using ButtonFn = bool(__cdecl*)(void*, int);
    using IsVirtualFn = bool(__cdecl*)(uint32_t);
    using NameForIdFn = const char*(__cdecl*)(uint32_t);
    using XGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

    bool want_sdl = true, want_x = true;
    HMODULE sdl = nullptr;
    WasInitFn was_init = nullptr;
    GetGamepadsFn get_gamepads = nullptr;
    FreeFn sdl_free = nullptr;
    FromIdFn from_id = nullptr;
    OpenFn open = nullptr;
    AxisFn axis = nullptr;
    ButtonFn button = nullptr;
    IsVirtualFn is_virtual = nullptr;
    using VendorFn=uint16_t(__cdecl*)(uint32_t);
    VendorFn vendor=nullptr;
    bool sony=true;
    NameForIdFn name_for_id = nullptr;
    void* gp = nullptr;
    uint32_t gp_id = 0;
    std::string gp_name;
    ULONGLONG next_scan = 0;
    XGetStateFn xget = nullptr;
    DWORD x_slot = XUSER_MAX_COUNT;
    ULONGLONG next_x_scan = 0;
    SvPad last{};
    uint32_t packet = 0;
    const char* source = "none";
    std::string last_logged;

    void init(const std::string& mode) {
        want_sdl = mode != "xinput";
        want_x = mode != "sdl";
        if (want_x) {
            HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
            if (!x) x = LoadLibraryW(L"xinput1_4.dll");  // VISE's proxy when present (bin\xinput1_4.dll)
            if (x) xget = reinterpret_cast<XGetStateFn>(GetProcAddress(x, "XInputGetState"));
        }
    }

    // Binds to an SDL3.dll larp already loaded (never loads it) once SDL's gamepad subsystem is up.
    bool attach_sdl() {
        if (!want_sdl) return false;
        if (sdl && GetModuleHandleW(L"SDL3.dll") == sdl) return was_init && (was_init(kSdlInitGamepad) & kSdlInitGamepad);
        sdl = GetModuleHandleW(L"SDL3.dll");
        if (!sdl) return false;
        auto p = [&](const char* n) { return GetProcAddress(sdl, n); };
        was_init = reinterpret_cast<WasInitFn>(p("SDL_WasInit"));
        get_gamepads = reinterpret_cast<GetGamepadsFn>(p("SDL_GetGamepads"));
        sdl_free = reinterpret_cast<FreeFn>(p("SDL_free"));
        from_id = reinterpret_cast<FromIdFn>(p("SDL_GetGamepadFromID"));
        open = reinterpret_cast<OpenFn>(p("SDL_OpenGamepad"));
        axis = reinterpret_cast<AxisFn>(p("SDL_GetGamepadAxis"));
        button = reinterpret_cast<ButtonFn>(p("SDL_GetGamepadButton"));
        is_virtual = reinterpret_cast<IsVirtualFn>(p("SDL_IsJoystickVirtual"));
        vendor=reinterpret_cast<VendorFn>(p("SDL_GetGamepadVendorForID"));
        name_for_id = reinterpret_cast<NameForIdFn>(p("SDL_GetGamepadNameForID"));
        if (!was_init || !get_gamepads || !sdl_free || !from_id || !axis || !button) {
            sdl = nullptr;
            return false;
        }
        return (was_init(kSdlInitGamepad) & kSdlInitGamepad) != 0;
    }

    // Once a second: the first real (non-virtual: vise-mnk adds a virtual one) gamepad SDL lists; larp's own handle
    // when it has one open (SDL_GetGamepadFromID), else our own open (SDL refcounts).
    void scan_sdl(ULONGLONG now) {
        if (now < next_scan) return;
        next_scan = now + 1000;
        if (!attach_sdl()) {
            gp = nullptr;
            return;
        }
        int n = 0;
        uint32_t* ids = get_gamepads(&n);
        if (!ids) {
            gp = nullptr;
            return;
        }
        void* found = nullptr;
        uint32_t found_id = 0;
        for (int i = 0; i < n && !found; ++i) {
            if (is_virtual && is_virtual(ids[i])) continue;
            void* g = from_id(ids[i]);
            if (!g && open) g = open(ids[i]);
            if (g) found = g, found_id = ids[i];
        }
        sdl_free(ids);
        if (found_id != gp_id || found != gp) {
            const char* nm = name_for_id && found_id ? name_for_id(found_id) : nullptr;
            gp_name = nm ? nm : (found ? "?" : "");
            auto vid=vendor && found_id ? vendor(found_id):0;
            sony=vid==0x054c || gp_name.find("DualSense")!=std::string::npos ||
                 gp_name.find("DualShock")!=std::string::npos ||
                 (!vid && gp_name.find("Xbox")==std::string::npos);
        }
        gp = found;
        gp_id = found_id;
    }

    // PlayStation pads: the touchpad click (SDL_GAMEPAD_BUTTON_TOUCHPAD). After read().
    bool touchpad() const { return gp && button && button(gp, 20); }

    static int16_t flip(int16_t v) { return v == -32768 ? int16_t(32767) : static_cast<int16_t>(-v); }

    SvPad read() {
        const ULONGLONG now = GetTickCount64();
        SvPad p{};
        scan_sdl(now);
        if (gp) {
            source = "SDL3";
            p.connected = 1;
            for (int b = 0; b < 15; ++b)
                if (kSdlToX[b] && button(gp, b)) p.buttons = static_cast<uint16_t>(p.buttons | kSdlToX[b]);
            p.left_x = axis(gp, 0);
            p.left_y = flip(axis(gp, 1));  // SDL Y is positive down, XInput positive up
            p.right_x = axis(gp, 2);
            p.right_y = flip(axis(gp, 3));
            auto trig = [](int16_t v) {
                return static_cast<uint8_t>(std::clamp((static_cast<int>(v) * 255 + 16383) / 32767, 0, 255));
            };
            p.left_trigger = trig(axis(gp, 4));
            p.right_trigger = trig(axis(gp, 5));
        } else if (want_x && xget) {
            source = "XInput";
            XINPUT_STATE st{};
            bool ok = false;
            if (x_slot < XUSER_MAX_COUNT) ok = xget(x_slot, &st) == ERROR_SUCCESS;
            if (!ok && now >= next_x_scan) {  // XInput is slow on empty slots: scan at most once a second
                next_x_scan = now + 1000;
                x_slot = XUSER_MAX_COUNT;
                for (DWORD i = 0; i < XUSER_MAX_COUNT && !ok; ++i)
                    if (xget(i, &st) == ERROR_SUCCESS) ok = true, x_slot = i;
            }
            if (ok) {
                p.connected = 1;
                p.buttons = st.Gamepad.wButtons;
                p.left_trigger = st.Gamepad.bLeftTrigger;
                p.right_trigger = st.Gamepad.bRightTrigger;
                p.left_x = st.Gamepad.sThumbLX;
                p.left_y = st.Gamepad.sThumbLY;
                p.right_x = st.Gamepad.sThumbRX;
                p.right_y = st.Gamepad.sThumbRY;
            }
        } else {
            source = "none";
        }
        testbridge::apply_pad(p);  // 2026-12-10 test bridge: `pad` override (no-op unless enabled and active)
        SvPad cmp = p;
        cmp.packet = last.packet;
        if (std::memcmp(&cmp, &last, sizeof(SvPad)) != 0) ++packet;
        p.packet = packet;
        last = p;
        return p;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------------------------------------------

struct alignas(16) Out16 {
    float v[4];
};

enum class SampleState { idle, probing };
struct Sampler {
    SampleState st = SampleState::idle;
    uint32_t generation = 0;
    float cx = 0, cy = 0, cz = 0, start_z = 0;
    int n = 0;
    float step = 1.5f;
    std::vector<float> h;  // NaN = probe failed
    std::vector<float> starts;     // 0.6.0: probe start z per point (follow mode)
    std::vector<uint32_t> order;   // 0.6.0: ring order from the centre (follow mode)
    float sk_x = 0, sk_y = 0;      // 0.6.0: player position when the pass began (skip diagnostics)
    size_t next = 0;
    ULONGLONG t0 = 0;
    uint64_t ticks = 0;
    const char* why = "";
    // last finished pass
    bool have = false;
    float last_cx = 0, last_cy = 0;
    uint32_t last_ok = 0, last_fail = 0, last_tris = 0, last_skipped_cells = 0;
    std::vector<SvHostTri> tris;
    ULONGLONG readback_at = 0;  // sv_ground_at check after a push
    // 0.7.1: the last finished grid (heights, NaN = failed), for coarse_ground_at (fine grid reference / retries,
    // fall guard checks); s.h is overwritten by the next pass while it runs
    std::vector<float> fh;
    float fx0 = 0, fy0 = 0, fstep = 1.5f;
    int fn = 0;
};

struct Hold {
    bool held = false;
    bool for_skate = false;
    vise::NativeHandle ped{};
    bool was_frozen = false, was_coll_disabled = false;
    vise::Vec3 at{};
    ULONGLONG check_at = 0, enforce_at = 0;
    uint32_t corrections = 0;
    bool ped_coll = false;  // 2026-12-09 (user): Debug "GTA ped" collision as last applied (skating / walking)
    ULONGLONG verify_until = 0, verify_next = 0;  // 2026-12-11: re-check the release (stuck on foot)
    uint32_t verify_fixes = 0;
    bool rel_bad = false, rel_fz = false, rel_cd = false;  // release readback wrong / last seen state
};

enum class SkateState { off, activating, active };

// 0.6.0 (2026-12-08) fall guard: last safe grounded spot + fall detection while ACTIVE.
struct Guard : fallguard::Timers {  // below_s, nofloor_s, prev_z, floor_top, falling (fall_guard_core.hpp)
    bool have_safe = false;
    vise::Vec3 safe{};       // ground point
    float safe_heading = 0;  // degrees (Skate heading)
    ULONGLONG next_safe = 0, cooldown_until = 0;
    uint32_t respawns = 0;
    // 0.7.1: after a respawn, wait until the world under the spot is valid (coarse cell, fine cell, runtime
    // sv_ground_at) before restarting; give up after fall_guard_restart_s (the player stays on foot)
    bool wait = false;
    const char* who = "safeguard";  // 2026-12-11: or "teleport" (world_wait_begin)
    vise::Vec3 spot{};
    ULONGLONG wait_t0 = 0, next_check = 0, next_wait_log = 0;
    uint32_t wait_gen = 0;    // the respawn resample's generation
    uint32_t pushes_seen = 0; // host world pushes counted at the last check
    ULONGLONG next_push = 0;  // earliest own push while the runtime check fails
    std::string last_miss;
};

struct Plugin {
    const vise_host_api_v1* host = nullptr;
    vise_handle_t tick{};
    vise_handle_t script{};  // instead of tick when VISE has no tick slot left
    vise_handle_t hurt_event{};  // "hurt_hit" of the "I'm Bleeding" script
    vise_handle_t wheel_event{}, drop_event{}, stow_event{}, weapon_event{}, take_event{}, pick_event{};
    Config cfg;
    std::wstring ini_path, bin_dir;
    Runtime run;
    PadReader pad;
    Sampler smp;
    Hold hold;
    Guard guard;  // 0.6.0
    SkateState skate = SkateState::off;
    ULONGLONG skate_since = 0, next_track = 0, next_out_log = 0;
    // 0.7.1: host world pushes so far; the spawn point of the last start and when ACTIVE began (stale first outputs:
    // after a quick restart the first sv_get_output still carried the old fall position, PORT.md section 19)
    uint32_t push_count = 0;
    vise::Vec3 spawn_at{NAN, NAN, NAN};
    ULONGLONG active_since = 0;
    uint32_t stale_skips = 0;
    blend::OldPlace old_place;
    blend::OldFall old_fall;
    bool stale_now = false;
    // 2026-12-09 lifecycle: this session started off the board (sv_lifecycle_enter); the runtime's lifecycle state
    // (read every tick while the runtime is live, logged on every change)
    bool life_session = false;
    bool life_have = false;
    SvLifecycleState life{};
    char life_out_state[64] = "";
    bool life_prepared_logged = false;
    ULONGLONG life_track_t0 = 0;
    bool life_in_vehicle = false;
    SvOutput out{};
    int32_t cam = 0;
    bool cam_on = false;
    LARGE_INTEGER qpc_freq{}, qpc_last{};
    float last_frame_dt = 0, last_wall_dt = 0;
    uint64_t ticks = 0;
    bool natives_failed_logged = false;

    // menu
    const MenuExtV1* menu = nullptr;
    ULONGLONG next_menu_try = 0;
    menu_handle_t page = 0;
    menu_handle_t settings_page=0;
    menu_handle_t items[48] = {};  // 2026-12-11 menu-cleanup: Start, Stop, Open skate menu, Status
    int item_count = 0;
    std::atomic<uint32_t> reqs{0};
};

Plugin* g = nullptr;

void logf(vise_log_level_t lvl, const char* fmt, ...) {
    if (!g || !g->host) return;
    char buf[1024];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    std::string s = "[skate] ";
    s += buf;
    vise::Host(g->host).log(lvl, s);
}
#define LOGI(...) logf(VISE_LOG_INFO, __VA_ARGS__)
#define LOGW(...) logf(VISE_LOG_WARN, __VA_ARGS__)

// ---------------------------------------------------------------------------------------------------------------
// native helpers (tick only)
// ---------------------------------------------------------------------------------------------------------------

bool nat(uint64_t hash, vise::NativeCall& c, const char* what) {
    const vise_status_t st = vise::Host(g->host).invoke_native(hash, c);
    if (st != VISE_OK) {
        LOGW("%s: invoke_native status %s (%d)", what, vise_status_name(st), static_cast<int>(st));
        return false;
    }
    return true;
}

vise::NativeHandle player_ped() {
    vise::NativeCall c;
    if (!nat(nh::PLAYER_PED_ID, c, "PLAYER_PED_ID")) return {};
    return c.return_handle(0);
}

bool same(const vise::NativeHandle& a, const vise::NativeHandle& b) { return a.lo == b.lo && a.hi == b.hi; }

bool ent_bool(uint64_t hash, const vise::NativeHandle& h, const char* what) {
    vise::NativeCall c;
    c.push_handle(h);
    return nat(hash, c, what) && c.return_bool(0);
}

// Headphones or ear plugs: 1 by the category of an item she wears, 2 by the tag the game's scripts take them off with, 0 nothing,
// -1 not known. Both on a copy of her outfit in a collection of our own, given back at once.
int over_her_ears() {
    vise::NativeCall ask;
    if (!nat(0xF3C87E2F9F2FF6B1ull, ask, "_REQUEST_OUTFIT_COLLECTION")) return -1;
    const uint32_t id = ask.return_u32(0);
    if (!id || (id & 0xFFFF) == 0xFFFF) return -1;
    int worn = -1;
    vise::NativeCall copy;
    copy.push_handle(player_ped());
    copy.push_u32(id);
    if (nat(0xB50C7619AE6B8700ull, copy, "_COPY_PED_OUTFIT_TO_COLLECTION") && copy.return_bool(0)) {
        uint32_t items[ears::kMostItems];
        const int n = ears::items_of(board::game_image(), id, [](uintptr_t a, void* to, size_t size) {
            SIZE_T got = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a), to, size, &got) && got == size;
        }, items);
        if (n >= 0) worn = 0;
        for (int i = 0; i < n; ++i) {
            vise::NativeCall c;
            c.push_u32(items[i]);
            if (nat(0xDD880D8F2B9452E2ull, c, "_GET_KIT_CATEGORY") && c.return_u32(0) == ears::kHeadphones) worn |= 1;
        }
        vise::NativeCall tag;
        tag.push_u32(id);
        tag.push_u32(ears::kHeadphones);
        if (nat(0xE046A2B252AF148Full, tag, "_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG")) worn = std::max(worn, 0) | (tag.return_bool(0) ? 2 : 0);
        static int logged = 0;
        if (logged < 3) ++logged, LOGI("ears: %d items in her outfit, answer %d", n, worn);
    }
    vise::NativeCall back;
    back.push_u32(id);
    nat(0x8D7FC24751107432ull, back, "_RELEASE_OUTFIT_COLLECTION");
    return worn;
}

bool exists(const vise::NativeHandle& h) { return h.valid() && ent_bool(nh::DOES_ENTITY_EXIST, h, "DOES_ENTITY_EXIST"); }

vise::Vec3 coords(const vise::NativeHandle& h) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_bool(false);
    if (!nat(nh::GET_ENTITY_COORDS, c, "GET_ENTITY_COORDS")) return {NAN, NAN, NAN};
    return c.return_vec3(0);
}

float heading_rad(const vise::NativeHandle& h) {
    vise::NativeCall c;
    c.push_handle(h);
    if (!nat(nh::GET_ENTITY_HEADING, c, "GET_ENTITY_HEADING")) return NAN;
    return c.return_f32(0);
}

void ent_set_bool(uint64_t hash, const vise::NativeHandle& h, bool v, const char* what) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_bool(v);
    nat(hash, c, what);
}

void set_collision(const vise::NativeHandle& h, bool on) {
    vise::NativeCall c;  // the scripts' form: SET_ENTITY_COLLISION(e, on, 0, 0)
    c.push_handle(h);
    c.push_bool(on);
    c.push_bool(false);
    c.push_bool(false);
    nat(nh::SET_ENTITY_COLLISION, c, "SET_ENTITY_COLLISION");
}

bool frozen(const vise::NativeHandle& h) { return ent_bool(nh::IS_ENTITY_FROZEN, h, "_IS_ENTITY_FROZEN"); }
bool coll_disabled(const vise::NativeHandle& h) {
    return ent_bool(nh::GET_ENTITY_COLLISION_DISABLED, h, "GET_ENTITY_COLLISION_DISABLED");
}

// Ground below (x, y, z): GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(v3, &z, &normal) -> bool. Both out-pointers are
// 16-byte aligned (VISE: the handler stores with vmovaps).
bool ground_probe(float x, float y, float z, float& gz, vise::Vec3* normal) {
    Out16 zo{}, no{};
    zo.v[0] = NAN;
    vise::NativeCall c;
    c.push_vec3({x, y, z});
    c.push_u64(reinterpret_cast<uint64_t>(&zo));
    c.push_u64(reinterpret_cast<uint64_t>(&no));
    if (!nat(nh::GET_GROUND_Z_AND_NORMAL, c, "GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD")) return false;
    const bool ok = c.return_bool(0);
    gz = zo.v[0];
    if (normal) *normal = {no.v[0], no.v[1], no.v[2]};
    return ok && std::isfinite(gz);
}

void disable_control(uint32_t action) {
    vise::NativeCall c;
    c.push_i32(kPad0);
    c.push_u32(action);
    c.push_bool(true);
    nat(nh::DISABLE_CONTROL_ACTION, c, "DISABLE_CONTROL_ACTION");
}

// 2026-12-09 vanishing cars: fixed by ini place_bools=0,0,0 (the 2nd bool ran GTA's teleport overlap clear; brain
// notes/2026-12-09-car-vanish.md). 2026-12-11 menu-cleanup: the "A/B: Keep cars" menu override is gone.
bool g_phone_unseen = false;  // her phone is up and the game says she is not drawn: once more, with SET_ENTITY_COORDS
void place_ped(const vise::NativeHandle& h, const vise::Vec3& p) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_vec3(p);
    // The first bool off ends every task she has (0x1CAB031 runs CLEAR_PED_TASKS_IMMEDIATELY's 0x1C97B40), so her phone
    // went away one frame after it came up. On while the phone is up or coming; ordinary riding is as before.
    c.push_bool(g->cfg.place_b[0] || camera::g_phone_camera.load() || camera::g_phone.load());
    c.push_bool(g->cfg.place_b[1]);
    c.push_bool(g->cfg.place_b[2]);
    c.push_f32(-1.0f);  // the scripts pass -1.0
    nat(nh::SET_ENTITY_COORDS_NO_OFFSET, c, "SET_ENTITY_COORDS_NO_OFFSET");
}

void set_heading(const vise::NativeHandle& h, float rad) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_f32(rad);
    nat(nh::SET_ENTITY_HEADING, c, "SET_ENTITY_HEADING");
}

float wrap_pi(float r) {
    if (!std::isfinite(r)) return 0.0f;
    r = std::fmod(r + kPi, 2.0f * kPi);
    if (r < 0) r += 2.0f * kPi;
    return r - kPi;
}

// Why the player can't skate (or be held) now; nullptr = fine. SK8V lifecycle.cpp Blocked(), the cheap part.
const char* blocked(const vise::NativeHandle& ped) {
    if (!ped.valid() || !exists(ped)) return "no player ped";
    if (ent_bool(nh::IS_ENTITY_DEAD, ped, "IS_ENTITY_DEAD")) return "dead";
    {
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_bool(true);
        if (nat(nh::IS_PED_DEAD_OR_DYING, c, "IS_PED_DEAD_OR_DYING") && c.return_bool(0)) return "dead or dying";
    }
    {
        vise::NativeCall c;  // the scripts' form: IS_PED_IN_ANY_VEHICLE(ped, 0, 0, 1)
        c.push_handle(ped);
        c.push_bool(false);
        c.push_bool(false);
        c.push_bool(true);
        if (nat(nh::IS_PED_IN_ANY_VEHICLE, c, "IS_PED_IN_ANY_VEHICLE") && c.return_bool(0)) return "in a vehicle";
    }
    if (!ent_bool(nh::IS_PED_ON_FOOT, ped, "IS_PED_ON_FOOT")) return "not on foot";
    return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------
// runtime
// ---------------------------------------------------------------------------------------------------------------

template <class Fn>
void sym(HMODULE m, Fn& fn, const char* name, std::string* missing) {
    fn = reinterpret_cast<Fn>(GetProcAddress(m, name));
    if (!fn && missing) *missing += (missing->empty() ? "" : ", ") + std::string(name);
}

void create_runtime(Plugin& p);

// At init: LoadLibraryW + exports + ABI check (no natives). sv_create only when data_root exists.
void load_runtime(Plugin& p) {
    Runtime& r = p.run;
    if (GetFileAttributesW(p.cfg.runtime_dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
        r.error = "runtime DLL not found: " + narrow(p.cfg.runtime_dll);
        LOGW("%s", r.error.c_str());
        return;
    }
    r.mod = LoadLibraryW(p.cfg.runtime_dll.c_str());
    if (!r.mod) {
        r.error = "LoadLibraryW(" + narrow(p.cfg.runtime_dll) + ") failed, error " + std::to_string(GetLastError());
        LOGW("%s", r.error.c_str());
        return;
    }
    std::string missing;
    SvApiVersionFn api = nullptr;
    sym(r.mod, api, "sv_api_version", &missing);
    sym(r.mod, r.create, "sv_create", &missing);
    sym(r.mod, r.destroy, "sv_destroy", &missing);
    sym(r.mod, r.activate, "sv_request_activate", &missing);
    sym(r.mod, r.deactivate, "sv_deactivate", &missing);
    sym(r.mod, r.step, "sv_step", &missing);
    sym(r.mod, r.output, "sv_get_output", &missing);
    sym(r.mod, r.tick_output, "sv_get_tick_output", nullptr);
    LOGI("Motion source: %s", r.tick_output ? "exact ticks available" : "legacy blended output");
    sym(r.mod, r.status_text, "sv_get_status_text", &missing);
    sym(r.mod, r.set_host_world, "sv_set_host_world", nullptr);
    sym(r.mod, r.track, "sv_lifecycle_track", nullptr);
    sym(r.mod, r.enter, "sv_lifecycle_enter", nullptr);          // 2026-12-09 lifecycle (optional)
    sym(r.mod, r.get_state, "sv_lifecycle_get_state", nullptr);  // 2026-12-09 lifecycle (optional)
    sym(r.mod, r.ground_at, "sv_ground_at", nullptr);
    sym(r.mod, r.collision_shapes, "sv_get_collision_shapes", nullptr);  // 2026-12-09 (user): debug view (optional)
    if (!missing.empty()) {
        r.error = "runtime is missing required exports: " + missing;
        LOGW("%s", r.error.c_str());
        return;
    }
    uint32_t abi = 0;
    auto call_api = [&] { abi = api(); };
    if (!guarded(call_api)) {
        r.error = "sv_api_version faulted";
        r.faulted = true;
        LOGW("%s", r.error.c_str());
        return;
    }
    r.abi = abi;
    if (abi != SKATEV_ABI_VERSION) {
        r.error = "runtime ABI " + std::to_string(abi) + ", host expects " + std::to_string(SKATEV_ABI_VERSION);
        LOGW("%s", r.error.c_str());
        return;
    }
    LOGI("runtime %s loaded: ABI %u; optional exports: sv_set_host_world %s, sv_lifecycle_track %s, sv_lifecycle_enter "
         "%s, sv_lifecycle_get_state %s, sv_ground_at %s; lifecycle start (board in hand) %s",
         narrow(p.cfg.runtime_dll).c_str(), abi, r.set_host_world ? "yes" : "NO (pre-gta6-port runtime)",
         r.track ? "yes" : "no", r.enter ? "yes" : "no", r.get_state ? "yes" : "no", r.ground_at ? "yes" : "no",
         !p.cfg.lifecycle ? "OFF (ini lifecycle=0: on the board at once, as before)"
         : r.enter        ? "ON (ini lifecycle=1)"
                          : "unavailable (no sv_lifecycle_enter: on the board at once, as before)");
    create_runtime(p);
}

// sv_create + gestures. Split out of load_runtime in 0.8.3 so a runtime whose worker died (status ERROR: the worker
// thread has exited, nothing clears it) can be destroyed and created again (recover_runtime).
void create_runtime(Plugin& p) {
    Runtime& r = p.run;
    if (p.cfg.data_root.empty() || GetFileAttributesW(p.cfg.data_root.c_str()) == INVALID_FILE_ATTRIBUTES) {
        LOGI("layer mode: data_root %s; sv_create not called (no Skate simulation). Sampler, pad, hold, controls "
             "and the menu work.",
             p.cfg.data_root.empty() ? "is empty" : ("not found: " + narrow(p.cfg.data_root)).c_str());
        return;
    }
    const std::string root = narrow(p.cfg.data_root);
    const std::string cache =
        p.cfg.world_cache.empty() ? root + "\\..\\gta6.svwc" : narrow(p.cfg.world_cache);
    const std::string logp = narrow(p.cfg.runtime_log);
    SvCreateInfo info{};
    info.size = sizeof(info);
    info.abi_version = SKATEV_ABI_VERSION;
    info.data_root_utf8 = root.c_str();
    info.world_cache_utf8 = cache.c_str();
    info.log_path_utf8 = logp.empty() ? nullptr : logp.c_str();
    info.skater_triangle_budget = 0;
    info.presentation_flags = p.cfg.presentation_flags;
    void* h = nullptr;
    auto call_create = [&] { h = r.create(&info); };
    if (!guarded(call_create)) {
        r.faulted = true;
        LOGW("sv_create faulted: runtime off");
        return;
    }
    r.rt = h;
    r.camera_sent = -1;
    LOGI("sv_create(data %s, cache %s, log %s, flags %u) -> %p", root.c_str(), cache.c_str(),
         logp.empty() ? "-" : logp.c_str(), p.cfg.presentation_flags, h);
    if (h) {
        auto set_g = reinterpret_cast<SvSetGesturesFn>(GetProcAddress(r.mod, "sv_set_gestures"));
        uint32_t ok = 0;
        const uint32_t* gs = p.cfg.gestures;
        auto call_g = [&] { ok = set_g ? set_g(h, gs[0], gs[1], gs[2], gs[3]) : 0; };
        if (!guarded(call_g)) ok = 0;
        LOGI("sv_set_gestures(up %u, down %u, left %u, right %u) -> %u%s", gs[0], gs[1], gs[2], gs[3], ok,
             set_g ? "" : " (export missing: a d-pad press while riding will stop the runtime)");
    }
}

void runtime_fault(const char* what) {
    g->run.faulted = true;
    LOGW("runtime call %s faulted: runtime switched off until restart", what);
}

bool rt_output(SvOutput& o, bool exact=false) {
    Runtime& r = g->run;
    if (!r.live()) return false;
    o = {};
    o.size = sizeof(o);
    uint32_t ok = 0;
    auto read = exact && r.tick_output ? r.tick_output : r.output;
    auto f = [&] { ok = read(r.rt, &o); };
    if (!guarded(f)) return runtime_fault("sv_get_output"), false;
    return ok != 0;
}

std::string rt_status_text() {
    Runtime& r = g->run;
    if (!r.live()) return {};
    char buf[256] = {};
    auto f = [&] { r.status_text(r.rt, buf, sizeof(buf)); };
    if (!guarded(f)) return runtime_fault("sv_get_status_text"), std::string();
    return buf;
}

const char* status_name(uint32_t s) {
    switch (s) {
        case SV_STATUS_LOADING: return "LOADING";
        case SV_STATUS_READY: return "READY";
        case SV_STATUS_ACTIVATING: return "ACTIVATING";
        case SV_STATUS_ACTIVE: return "ACTIVE";
        case SV_STATUS_ERROR: return "ERROR";
        default: return "?";
    }
}

// ---- 2026-12-09 lifecycle (PORT.md section 35) --------------------------------------------------------------------
// SK8V's seamless lifecycle (skatev_runtime.h "lifecycle (ABI 8)", SK8V host main.cpp TryEnter / Track): while not
// skating the player's position goes to sv_lifecycle_track every 250 ms (the first call prepares the Skate session on
// the runtime's worker); the start chord calls sv_lifecycle_enter with the usual spawn: Skate starts with the skater
// standing off the board, board in hand (BipedGround, SkateboardController possession 1); the player's Y mounts and
// dismounts inside Skate; the put-away chord (LB + d-pad right) is the only way back to GTA (sv_deactivate, board
// hidden). ini lifecycle=0, a runtime without sv_lifecycle_enter, or an enter refused: sv_request_activate as before.
const char* life_phase_name(uint32_t p) {
    switch (p) {
        case SV_LIFECYCLE_INACTIVE: return "INACTIVE";
        case SV_LIFECYCLE_MOUNTING: return "MOUNTING";
        case SV_LIFECYCLE_RIDING: return "RIDING";
        case SV_LIFECYCLE_DISMOUNTING: return "DISMOUNTING";
        case SV_LIFECYCLE_RELEASED: return "RELEASED";
        default: return "?";
    }
}
const char* possession_name(uint32_t p) {  // SkateboardController +448 (overlay bridge/lifecycle.rs)
    switch (p) {
        case 0: return "riding/stopped";
        case 1: return "held";
        case 2: return "released";
        case 3: return "hidden";
        case 4: return "retrieving";
        default: return "?";
    }
}
const char* skate_state_name(uint32_t s) {  // PhysicalStateId (overlay skate-core player/state.rs)
    switch (s) {
        case 100: return "PhysicsGround";
        case 101: return "SlideGround";
        case 102: return "RevertGround";
        case 103: return "GroundAnimation";
        case 104: return "Skitching";
        case 105: return "FollowPath";
        case 200: return "PhysicsAir";
        case 201: return "KnownAir";
        case 202: return "PhysicsAirSecondary";
        case 300: return "WipeoutGround";
        case 500: return "BipedGround";
        case 501: return "BipedAir";
        case 502: return "OffBoardPushing";
        case 503: return "LandingOnDeck";
        case 700: return "Sleeping";
        case 701: return "Nonspecific";
        case 702: return "Teleporting";
        default: return s >= 400 && s <= 405 ? "Grind" : s >= 600 && s <= 602 ? "Plant" : "?";
    }
}

bool life_read(SvLifecycleState& st) {
    Runtime& r = g->run;
    if (!r.live() || !r.get_state) return false;
    st = {};
    st.size = sizeof(st);
    uint32_t ok = 0;
    auto f = [&] { ok = r.get_state(r.rt, &st); };
    if (!guarded(f)) return runtime_fault("sv_lifecycle_get_state"), false;
    return ok != 0;
}

// Off the board as Skate sees it (the bail detector and the fall guard must not act on these).
bool life_off_board() {
    if (!g->life_have) return false;
    const uint32_t ph = g->life.phase, ss = g->life.skate_state;
    // 2026-12-10 (user): Y with the card open left the phase at DISMOUNTING while Skate kept riding (PhysicsGround), so
    // boost / jump refused "not on the board". Mount / dismount phases count only when Skate is not in physics riding.
    const bool physics_riding = ss == 100 || ss == 200 || ss == 201;  // PhysicsGround, PhysicsAir, KnownAir
    return ((ph == SV_LIFECYCLE_MOUNTING || ph == SV_LIFECYCLE_DISMOUNTING) && !physics_riding) ||
           ph == SV_LIFECYCLE_RELEASED ||
           g->life.board_possession == 1u || (g->life.skate_state >= 500 && g->life.skate_state <= 503) ||
           g->life.skate_state == 702;
}

// Every tick: read the runtime's lifecycle state and log every change of phase / possession / Skate state / prepared.
void life_tick() {
    Plugin& p = *g;
    SvLifecycleState st{};
    if (!life_read(st)) {
        p.life_have = false;
        return;
    }
    const SvLifecycleState old = p.life;
    const bool first = !p.life_have;
    p.life = st;
    p.life_have = true;
    if (st.prepared && !p.life_prepared_logged) {
        p.life_prepared_logged = true;
        LOGI("lifecycle: Skate session prepared in the background (%.0f ms on the worker, %llu ms after the first "
             "track; session builds %u, collision builds %u, working set centre (%.1f, %.1f, %.1f))",
             st.last_prepare_ms, p.life_track_t0 ? GetTickCount64() - p.life_track_t0 : 0ull, st.session_builds,
             st.collision_builds, st.collision_center.x, st.collision_center.y, st.collision_center.z);
    }
    if (!first && st.phase == old.phase && st.board_possession == old.board_possession &&
        st.skate_state == old.skate_state && st.preparing == old.preparing && st.prepared == old.prepared)
        return;
    LOGI("lifecycle: phase %s (%u), board %s (%u), Skate state %s (%u)%s%s | prepared %u preparing %u building %u | "
         "skating %s, session %s",
         life_phase_name(st.phase), st.phase, possession_name(st.board_possession), st.board_possession,
         skate_state_name(st.skate_state), st.skate_state, p.skate != SkateState::off ? ", output state '" : "",
         p.skate != SkateState::off ? (std::string(p.out.state_utf8) + "'").c_str() : "", st.prepared, st.preparing,
         st.building, p.skate == SkateState::off ? "off" : p.skate == SkateState::active ? "ACTIVE" : "activating",
         p.life_session ? "lifecycle (board in hand)" : "on the board (sv_request_activate)");
}
// ---- end 2026-12-09 lifecycle helpers ----

// ---------------------------------------------------------------------------------------------------------------
// 1. ground sampler
// ---------------------------------------------------------------------------------------------------------------

// 0.5.0: `centre` (optional) = sample around this point instead of the player, probing down from `probe_z` (a
// marker return / teleport: the player z may already have fallen).
void sample_begin(const char* why, const vise::Vec3* centre = nullptr, float probe_z = NAN) {
    Sampler& s = g->smp;
    vise::Vec3 at{NAN, NAN, NAN};
    if (centre) {
        at = *centre;
    } else {
        const vise::NativeHandle ped = player_ped();
        if (ped.valid()) at = coords(ped);
    }
    if (!std::isfinite(at.x + at.y + at.z)) {
        LOGW("sample (%s): no player position", why);
        return;
    }
    s.step = g->cfg.sampler_step;
    s.n = static_cast<int>(std::floor(g->cfg.sampler_size / s.step)) + 1;
    s.cx = at.x;
    s.cy = at.y;
    s.cz = at.z;
    s.start_z = std::isfinite(probe_z) ? probe_z : at.z + g->cfg.probe_up;
    if (g->cfg.sampler_follow && !std::isfinite(probe_z)) {
        // 0.6.0: the centre starts follow_up above the ground under the player (origin ~1 m above the feet), not
        // probe_up (6 m) above the origin: indoors that found the flight / floor above.
        float feet = NAN;
        if (!ground_probe(at.x, at.y, at.z + 0.5f, feet, nullptr) || feet < at.z - 3.0f) feet = at.z - g->cfg.ped_z_offset;
        s.start_z = feet + g->cfg.follow_up;
    }
    s.h.assign(static_cast<size_t>(s.n) * static_cast<size_t>(s.n), NAN);
    s.starts.assign(s.h.size(), NAN);
    if (s.order.size() != s.h.size()) {  // ring order (Chebyshev rings from the middle point)
        s.order.clear();
        const int m = s.n / 2;
        for (int r = 0; r <= m + 1; ++r)
            for (int j = 0; j < s.n; ++j)
                for (int i = 0; i < s.n; ++i)
                    if (std::max(std::abs(i - m), std::abs(j - m)) == r)
                        s.order.push_back(static_cast<uint32_t>(j * s.n + i));
    }
    {
        const vise::NativeHandle pp = player_ped();
        const vise::Vec3 me = pp.valid() ? coords(pp) : at;
        s.sk_x = std::isfinite(me.x) ? me.x : at.x;
        s.sk_y = std::isfinite(me.y) ? me.y : at.y;
    }
    s.next = 0;
    s.t0 = GetTickCount64();
    s.ticks = 0;
    s.why = why;
    s.st = SampleState::probing;
    ++s.generation;
    LOGI("sample g%u (%s): %dx%d probes, step %.2f m, centre (%.1f, %.1f, %.1f), probe start z %.1f%s, budget %u/tick",
         s.generation, why, s.n, s.n, s.step, at.x, at.y, at.z, s.start_z,
         g->cfg.sampler_follow ? " (centre; then inward ground + sampler_follow_up, ring by ring)" : "",
         g->cfg.sampler_budget);
}

marker::Current marker_current() {
    const Sampler& s = g->smp;
    marker::Current c;
    c.tris = &s.tris;
    c.have = s.have;
    c.cx = s.last_cx;
    c.cy = s.last_cy;
    c.cz = s.cz;
    c.half = (s.n > 1 ? (s.n - 1) * s.step : g->cfg.sampler_size) * 0.5f;
    c.generation = s.generation;
    return c;
}

// 0.7.1 (2026-12-08): ground of the last finished coarse grid under (x, y): bilinear when the 4 corners are known,
// else the nearest known corner of that cell; false outside the grid / nothing known. Used by the fine grid (start
// reference, retries) and the fall guard.
bool coarse_ground_at(float x, float y, float& z) {
    if (!g) return false;
    const Sampler& s = g->smp;
    if (s.fn < 2 || s.fh.size() != static_cast<size_t>(s.fn) * static_cast<size_t>(s.fn)) return false;
    const float fx = (x - s.fx0) / s.fstep, fy = (y - s.fy0) / s.fstep;
    const int i = static_cast<int>(std::floor(fx)), j = static_cast<int>(std::floor(fy));
    if (i < 0 || j < 0 || i + 1 >= s.fn || j + 1 >= s.fn) return false;
    auto at = [&](int a, int b) { return s.fh[static_cast<size_t>(b) * static_cast<size_t>(s.fn) + static_cast<size_t>(a)]; };
    const float a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1), d = at(i, j + 1);
    const float u = fx - static_cast<float>(i), v = fy - static_cast<float>(j);
    if (std::isfinite(a + b + c + d)) {
        z = (a * (1 - u) + b * u) * (1 - v) + (d * (1 - u) + c * u) * v;
        return true;
    }
    const float cand[4] = {a, b, c, d};
    const float cu[4] = {0, 1, 1, 0}, cv[4] = {0, 0, 1, 1};
    float best = INFINITY;
    for (int k = 0; k < 4; ++k) {
        if (!std::isfinite(cand[k])) continue;
        const float dd = (u - cu[k]) * (u - cu[k]) + (v - cv[k]) * (v - cv[k]);
        if (dd < best) best = dd, z = cand[k];
    }
    return std::isfinite(best);
}

// 0.7.1: is there an up-facing triangle under (x, y) in `tris` (plan view), not higher than max_z (a roof / deck
// above a skater who is under it does not count)?
bool tri_under(const std::vector<SvHostTri>& tris, size_t from, size_t to, float x, float y, float* zout,
               float max_z = INFINITY) {
    for (size_t k = from; k < to; ++k) {
        const SvHostTri& t = tris[k];
        const float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, uz = t.b.z - t.a.z;
        const float vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, vz = t.c.z - t.a.z;
        const float nz = ux * vy - uy * vx;
        const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz;
        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nl < 1e-8f || std::fabs(nz) / nl < 0.2f) continue;  // walls / risers
        // barycentric in plan
        const float px = x - t.a.x, py = y - t.a.y;
        const float l1 = (px * vy - py * vx) / nz, l2 = (ux * py - uy * px) / nz;
        if (l1 < -1e-4f || l2 < -1e-4f || l1 + l2 > 1.0001f) continue;
        const float z = t.a.z + l1 * uz + l2 * vz;
        if (z > max_z) continue;
        if (zout) *zout = z;
        return true;
    }
    return false;
}

// 0.4.0 (2026-12-08): one sv_set_host_world push = the last heightfield + the wall quads (world_walls.cpp). Each push
// replaces the runtime's whole host set; the generation sent is a push counter (the runtime only logs it).
// 0.7.1: never pushes a world with nothing under the skater (the 0.7.0 log: fine probes all failed, the coarse cells
// under the fine square were dropped anyway, sv_ground_at at the player returned 0 and the skater fell through 0.65 s
// after the start). Order: coarse cells covered by fine cells only (world_fine filter_coarse); if the skater's point
// is still empty, the whole coarse grid; then a 1.5 m patch at the probed ground; else the push is skipped.
// 0.8.0 (2026-12-08, PORT.md section 21): push throttle + baked cells + collision-view sources. A push is skipped when
// the composed set hashes the same as the last one sent, and coalesced to at most one per push_min_ms (the skipped
// request is flushed by the tick as "deferred"); "safeguard respawn check" and the first push of a sample are urgent
// (sent at once: the fall guard waits for push_count to change). Baked cells (world_bake.cpp) replace the coarse /
// fine / wall triangles of the sub-tiles they cover. Source per triangle: 0 coarse, 1 fine, 2 wall, 3 top strip,
// 4 rail, 5 baked, 7 marker tile (kept for the collision view only while it is on).
struct PushStats {
    uint64_t sent = 0, same = 0, deferred = 0;
    double compose_us = 0, send_us = 0;
    uint32_t last_tris = 0, last_baked = 0, last_bake_dropped = 0;
} g_push;
// 0.8.3: in-place compaction of triangles that are non-finite, have an edge under 1 mm or an area under 1 mm^2.
uint32_t drop_degenerate(std::vector<SvHostTri>& all, std::vector<uint8_t>& kinds) {
    size_t w = 0;
    uint32_t dropped = 0;
    auto fin = [](const SvVec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    for (size_t i = 0; i < all.size(); ++i) {
        const SvHostTri& t = all[i];
        bool ok = fin(t.a) && fin(t.b) && fin(t.c);
        if (ok) {
            const float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, uz = t.b.z - t.a.z;
            const float vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, vz = t.c.z - t.a.z;
            const float wx = t.c.x - t.b.x, wy = t.c.y - t.b.y, wz = t.c.z - t.b.z;
            const float cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
            const float area2 = cx * cx + cy * cy + cz * cz;  // (2 * area)^2
            const float e = 1e-6f;                             // (1 mm)^2
            ok = area2 > 4e-12f && ux * ux + uy * uy + uz * uz > e && vx * vx + vy * vy + vz * vz > e &&
                 wx * wx + wy * wy + wz * wz > e;
        }
        if (!ok) {
            ++dropped;
            continue;
        }
        if (w != i) {
            all[w] = all[i];
            if (i < kinds.size()) kinds[w] = kinds[i];
        }
        ++w;
    }
    all.resize(w);
    kinds.resize(w);
    return dropped;
}

bool g_push_pending = false;
ULONGLONG g_push_last_ms = 0;
uint64_t g_push_hash = 0;
int g_push_min_ms = 3000;
std::atomic<bool> g_view_on{false};  // "Show Skate collision" (0.8.5: the triangles live in collision_view.cpp)
std::atomic<bool> g_gun_free{false};  // 2026-12-10 experiment: this aim leaves GTA's actions enabled (gun::set_aim)
bool g_aim_only = false;  // 2026-12-09 dynobj: the view is up only for the Review page aim cursor (no triangles)

// 2026-12-10 (user) wipeout modes: the runtime (Skate engine patch 0055) drops wipeout request reasons whose bit is
// set in SKATEV_WIPEOUT_IGNORE (hex, read live). forgiving = the ini list (landing / balance reasons by default),
// off = all 34 reasons (a fall the engine itself flags, 2480 bit 3, still happens).
std::atomic<int> g_wipeouts{1};  // 0 normal, 1 forgiving (default since 2026-12-11), 2 off
uint64_t g_wipe_forgiving = 0;
constexpr const char* kWipeNames[3] = {"normal", "forgiving", "off"};
void wipeouts_apply() {
    const int m = g_wipeouts.load();
    const uint64_t mask = m == 2 ? (1ull << 34) - 1 : m == 1 ? g_wipe_forgiving : 0;
    wchar_t hex[24];
    std::swprintf(hex, 24, L"%llx", static_cast<unsigned long long>(mask));
    SetEnvironmentVariableW(L"SKATEV_WIPEOUT_IGNORE", mask ? hex : nullptr);
    LOGI("wipeouts: %s (SKATEV_WIPEOUT_IGNORE=%ls)", kWipeNames[m], mask ? hex : L"unset");
}
void VISE_CALL on_wipeouts_next(void*) {
    g_wipeouts.store((g_wipeouts.load() + 1) % 3);
    wipeouts_apply();
}

uint64_t hash_tris(const std::vector<SvHostTri>& v) {
    uint64_t h = 1469598103934665603ull ^ v.size();
    const uint64_t* w = reinterpret_cast<const uint64_t*>(v.data());
    const size_t n = v.size() * sizeof(SvHostTri) / 8;
    for (size_t i = 0; i < n; ++i) h = (h ^ w[i]) * 1099511628211ull;
    return h;
}

// 2026-12-09 clearfast: the composed set lives here (was static in push_host_world): while the rail clearance runs on
// its job thread (rails_clear_async) the set is out (rails::clear_submit) and push_finish() runs on a later tick
// (push_poll). What the push's log line needs from the compose part travels in g_pctx.
std::vector<SvHostTri> g_push_all;
constexpr uint8_t kGtaFloorKind = 23;    // Leonida's own floor where Skate's map has none (rebuilt at once, as a mover)
constexpr uint8_t kStaticMoverKind = 22;  // 2026-12-11 bridge-static: push kind of still movers (collision view: static)
std::vector<uint8_t> g_push_kinds;
struct PushCtx {
    const char* why = "";
    bool urgent = false, view_req = false;
    size_t coarse_kept = 0, before_clear = 0;
    uint32_t coarse_dropped = 0, fine_tris = 0, baked_tris = 0, bake_dropped = 0, wall_tris = 0, marker_tris = 0,
             patch_tris = 0, generation = 0;
    uint64_t static_sig = 0;  // 2026-12-11 bridge-static: the promoted movers this compose carries (dynamic::static_sig)
    float qx = NAN, qy = NAN, under_z = NAN;
    const char* under = "";
    ULONGLONG now_ms = 0;
} g_pctx;
// Inside a building. Skate's map has none of the game's interiors: there Leonida's own floor and walls go to Skate.
namespace indoors {
constexpr uint64_t kOfEntity = 0xA89B909E4BE89767ull, kAt = 0xA3B96F8F322C9361ull;  // GET_INTERIOR_FROM_ENTITY / _AT_COORDS
int room = 0;             // her interior, 0 outside
ULONGLONG until = 0;      // a few seconds past the door it still counts
bool by_place = true;     // the game tells it for a place too (else: all of the fine square, while she is in one)
std::unordered_map<uint64_t, bool> seen;  // by metre
ULONGLONG seen_until = 0;

int at(float x, float y, float z) {
    vise::NativeCall c;
    c.push_vec3({x, y, z});
    return nat(kAt, c, "GET_INTERIOR_AT_COORDS") ? c.return_i32(0) : 0;
}
bool on() { return room != 0 || GetTickCount64() < until; }
bool inside(float x, float y, float z) {
    if (room && !by_place) return true;
    const auto m = [](float v) { return static_cast<uint64_t>(static_cast<int64_t>(std::floor(v)) & 0x1FFFFF); };
    const auto [it, fresh] = seen.try_emplace(m(x) << 42 | m(y) << 21 | m(z + 0.5f), false);
    if (fresh) it->second = at(std::floor(x) + 0.5f, std::floor(y) + 0.5f, z + 0.5f) != 0;
    return it->second;
}
// True when she went in or out.
bool tick(ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now < next) return false;
    next = now + 200;
    if (now >= seen_until) seen.clear(), seen_until = now + 5000;
    const vise::NativeHandle ped = player_ped();
    const vise::Vec3 p = coords(ped);
    if (!std::isfinite(p.x + p.y + p.z)) return false;
    vise::NativeCall c;
    c.push_handle(ped);
    int r = nat(kOfEntity, c, "GET_INTERIOR_FROM_ENTITY") ? c.return_i32(0) : 0;
    const int here = at(p.x, p.y, p.z);
    if (r) by_place = here != 0;
    else r = here;
    if (r) until = now + 3000;
    const bool was = room != 0;
    if (r != room) {
        LOGI("indoors: interior %d -> %d at (%.1f, %.1f, %.1f)%s", room, r, p.x, p.y, p.z, r && !by_place ? " (the game has none for the place itself)" : "");
        seen.clear();
    }
    room = r;
    fine::set_indoor(on());
    walls::set_indoor(on());
    return was != (r != 0);
}
}  // namespace indoors

const char* g_push_after = nullptr;  // an urgent push asked for while the set was out: run once it is back
uint64_t g_push_waited = 0, g_push_stale = 0;  // requests while out / results dropped (rails changed meanwhile)

void push_finish(const PushCtx& c, uint32_t clear_hits);

void push_host_world(const char* why) {
    Sampler& s = g->smp;
    Runtime& r = g->run;
    if (!r.live() || !r.set_host_world || !s.have) return;
    const ULONGLONG now_ms = GetTickCount64();
    // 2026-12-10 (measured rides, brain skate/notes/2026-12-10-perf-measured-ride.md): every push is a full runtime
    // rebuild; a 3 s throttle for all of them left new floor behind at speed (falls), so floor sources go at once and
    // only the noisy ones (rails, walls, edges, ramps, object collision, deferred) wait push_min_ms
    static constexpr const char* kFloor[] = {"safeguard respawn check", "sample", "world cache", "baked cells",
                                             "baked layer", "fine", "bail remount check",
                                             "movers"};  // 2026-12-11 bridge-static: a moving leaf's static copy goes at once
    bool urgent = g->push_count == 0;
    for (const char* f : kFloor) urgent = urgent || std::strcmp(why, f) == 0;
    // 0.8.5 (PORT.md section 27): the collision view asks for one compose when it turns on (not throttled; the set is
    // only sent when it differs from the last push, as any push)
    const bool view_req = std::strcmp(why, "collision view") == 0;
    if (rails::clear_busy()) {  // 2026-12-09 clearfast: a set is out for its clearance: compose again once it is back
        if (!g_push_pending) ++g_push_waited;
        g_push_pending = true;
        if (urgent || view_req) g_push_after = why;
        return;
    }
    if (!urgent && !view_req && now_ms < g_push_last_ms + static_cast<ULONGLONG>(g_push_min_ms)) {
        if (!g_push_pending) ++g_push.deferred;
        g_push_pending = true;
        return;
    }
    const int64_t tc0 = perf::now();
    perf::Scope ps(perf::kPush);
    std::vector<SvHostTri>& all = g_push_all;
    std::vector<uint8_t>& kinds = g_push_kinds;
    static ULONGLONG next_skip_log = 0;
    all.clear();
    kinds.clear();
    // 0.6.0: the coarse cells under the fine grid's square are replaced by the fine mesh (world_fine.cpp).
    // 2026-12-09 auto collision switch (auto_coll.hpp): off = no live coarse / fine ground at all
    const bool auto_coll = autocoll::on();
    uint32_t coarse_dropped = auto_coll ? fine::filter_coarse(s.tris, all) : 0;
    size_t coarse_kept = all.size();
    kinds.resize(all.size(), 0);
    if (auto_coll) fine::append(all);
    kinds.resize(all.size(), 1);
    uint32_t fine_tris = static_cast<uint32_t>(all.size() - coarse_kept);
    // 0.8.0: baked cells replace coarse + fine where they cover
    uint32_t bake_dropped = bake::filter(all, 0, &kinds);
    const size_t before_bake = all.size();
    bake::append(all, &kinds);
    // 2026-12-09 worldcache (PORT.md section 44): the exact map tiles (kind 21); user-bake triangles under their
    // coverage are dropped first (wcache_wins=1), tile triangles under a prebake layer are left out
    wcache::filter_baked(all, before_bake, kinds);
    wcache::append(all, &kinds);
    const uint32_t baked_tris = static_cast<uint32_t>(all.size() - before_bake);
    // The skater's point: the runtime's skater while skating, else the player's feet.
    float qx = NAN, qy = NAN, qz = NAN;
    if (g->skate == SkateState::active && std::isfinite(g->out.skater_position.x + g->out.skater_position.y)) {
        qx = g->out.skater_position.x, qy = g->out.skater_position.y, qz = g->out.skater_position.z;
    } else {
        const vise::Vec3 at = coords(player_ped());
        qx = at.x, qy = at.y, qz = at.z - g->cfg.ped_z_offset;
    }
    // Leonida's own ground where Skate's map has none, or she drops through: in a building, on a drawbridge without a
    // collision file, and anywhere else she stands well above the map's floor (kept until she is away from there).
    if (!auto_coll && std::isfinite(qx + qy + qz)) {
        static vise::Vec3 hole{NAN, NAN, NAN};
        float mz = NAN, gz = NAN;
        const bool floor = tri_under(all, 0, all.size(), qx, qy, &mz, qz + 1.5f);
        if ((!floor || mz < qz - 1.0f) && ground_probe(qx, qy, qz + 1.0f, gz, nullptr) && gz > qz - 3.0f && (!floor || gz > mz + 1.0f)) hole = {qx, qy, gz};
        const bool lost = std::hypot(hole.x - qx, hole.y - qy) < 12.0f, bridge = dynamic::bridge_without_floor(qx, qy);
        static std::vector<SvHostTri> ground;
        ground.clear();
        fine::append(ground);
        const uint32_t n = gaps::fill(all, ground, lost || bridge ? gaps::kNear : -1.0f, indoors::inside);
        kinds.resize(all.size(), kGtaFloorKind);
        fine_tris += n;
        static ULONGLONG next_log = 0;
        if (n && now_ms >= next_log) {
            next_log = now_ms + 5000;
            LOGI("floor: %u triangles of GTA's ground fill Skate's map around (%.1f, %.1f, %.1f): %s", n, qx, qy, qz,
                 indoors::on() ? "indoors" : bridge ? "a bridge without a collision file" : lost ? "the map has none under her" : "a building near her");
        }
    }
    const char* under = "n/a (no position)";
    float under_z = NAN;
    uint32_t patch_tris = 0;
    if (std::isfinite(qx + qy)) {
        under = "ok";
        const float ceiling=std::isfinite(qz)?qz+1.5f:INFINITY;
        if (ramps::supports(qx,qy,ceiling,&under_z,tri_under)) under="placed ramp";
        else if (!tri_under(all, 0, all.size(), qx, qy, &under_z, ceiling)) {
            if (auto_coll && (coarse_dropped || bake_dropped)) {  // keep the whole coarse grid (and no baked filter)
                all.clear();
                kinds.clear();
                all.insert(all.end(), s.tris.begin(), s.tris.end());
                coarse_kept = all.size();
                coarse_dropped = 0;
                bake_dropped = 0;
                kinds.resize(all.size(), 0);
                fine::append(all);
                kinds.resize(all.size(), 1);
                fine_tris = static_cast<uint32_t>(all.size() - coarse_kept);
                under = "EMPTY with the fine / bake filter: full coarse grid kept";
            }
            if (!tri_under(all, 0, all.size(), qx, qy, &under_z, std::isfinite(qz) ? qz + 1.5f : INFINITY)) {
                // probe from above the best known ground (safe spot nearby, coarse, else the point itself)
                float ref = NAN;
                const Guard& gd = g->guard;
                if (gd.have_safe && std::hypot(gd.safe.x - qx, gd.safe.y - qy) < 4.0f) ref = gd.safe.z;
                float cz = NAN;
                if (!std::isfinite(ref) && coarse_ground_at(qx, qy, cz)) ref = cz;
                if (!std::isfinite(ref) && std::isfinite(qz)) ref = qz;
                float gz = NAN;
                if (std::isfinite(ref) && ground_probe(qx, qy, ref + g->cfg.follow_up, gz, nullptr) && std::isfinite(gz)) {
                    const float h = 0.75f;
                    const SvVec3 a{qx - h, qy - h, gz}, b{qx + h, qy - h, gz}, c{qx + h, qy + h, gz}, d{qx - h, qy + h, gz};
                    all.push_back({a, b, c, 0});  // CCW from above: up-facing
                    all.push_back({a, c, d, 0});
                    kinds.resize(all.size(), auto_coll ? 1 : kGtaFloorKind);
                    patch_tris = 2;
                    under_z = gz;
                    under = "EMPTY: 1.5 m patch added at the probed ground";
                } else {
                    if (GetTickCount64() >= next_skip_log) {
                        next_skip_log = GetTickCount64() + 2000;
                        LOGW("host world push (%s) SKIPPED: nothing under the skater at (%.2f, %.2f, %.2f) in %zu "
                             "triangles (coarse g%u, %u fine) and no ground probed there (from %.2f): the runtime keeps "
                             "its previous world",
                             why, qx, qy, qz, all.size(), s.generation, fine_tris, ref + g->cfg.follow_up);
                    }
                    return;
                }
            }
        }
    }
    const size_t before_walls = all.size();
    static std::vector<uint8_t> wk;
    wk.clear();
    if (auto_coll) walls::append(all, &wk);  // 2026-12-09 auto collision switch
    else if (indoors::on() && std::isfinite(qz)) {
        static std::vector<SvHostTri> w;
        static std::vector<uint8_t> k;
        w.clear(), k.clear();
        walls::append(w, &k);
        gaps::walls_inside(all, wk, w, k, qz + 1.0f, indoors::inside);
    }
    for (uint8_t k : wk) kinds.push_back(static_cast<uint8_t>(2 + k));
    kinds.resize(all.size(), 2);
    const uint32_t wall_tris = static_cast<uint32_t>(all.size() - before_walls);
    const uint32_t marker_tris = marker::append(all, marker_current());  // 0.5.0: collision kept at the marker
    kinds.resize(all.size(), 7);
    // 2026-12-09 ramps: placed ramps / ledges / rails replace what was raised over their footprints (kind 10)
    ramps::append(all, kinds);
    dynamic::append_static(all, kinds, kStaticMoverKind);  // 2026-12-11 bridge-static: still movers (drawbridge leaves)
    orails::append_collision(all, &kinds);  // 2026-12-09 rail-editor: user collision prims (kind 9), cleared like the rest
    // 0.8.2 (PORT.md section 24): every non-rail triangle is clipped out of the emitted rails' acceptance volumes
    PushCtx c;
    c.why = why, c.urgent = urgent, c.view_req = view_req;
    c.coarse_kept = coarse_kept, c.before_clear = all.size();
    c.coarse_dropped = coarse_dropped, c.fine_tris = fine_tris, c.baked_tris = baked_tris, c.bake_dropped = bake_dropped;
    c.wall_tris = wall_tris, c.marker_tris = marker_tris, c.patch_tris = patch_tris, c.generation = s.generation;
    c.qx = qx, c.qy = qy, c.under_z = under_z, c.under = under, c.now_ms = now_ms;
    c.static_sig = dynamic::static_sig();
    if (rails::clear_async()) {
        // 2026-12-09 clearfast: the pass runs on the job thread; push_poll() finishes this push when the clipped set is
        // back (the runtime only ever gets a whole set: nothing is sent until then)
        g_pctx = c;
        rails::clear_submit(all, kinds);
        g_push.compose_us += static_cast<double>(perf::now() - tc0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
        return;
    }
    const uint32_t clear_hits = rails::clear_volumes(all, kinds);
    g_push.compose_us += static_cast<double>(perf::now() - tc0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    push_finish(c, clear_hits);
}

// 2026-12-09 clearfast: the push after the clearance (rails, degenerate drop, runtime check snapshot, hash, view, send).
void push_finish(const PushCtx& c, uint32_t clear_hits) {
    Sampler& s = g->smp;
    Runtime& r = g->run;
    if (!r.live() || !r.set_host_world || !s.have) return;
    const int64_t tc0 = perf::now();  // (perf: inside push_host_world's kPush scope, or push_poll's)
    std::vector<SvHostTri>& all = g_push_all;
    std::vector<uint8_t>& kinds = g_push_kinds;
    const char* why = c.why;
    const bool urgent = c.urgent, view_req = c.view_req;
    const ULONGLONG now_ms = c.now_ms;
    const int64_t clear_delta = static_cast<int64_t>(all.size()) - static_cast<int64_t>(c.before_clear);
    const size_t before_rails = all.size();
    rails::append(all, &kinds);  // rail strips (world_rails.cpp): kinds 4 table / props, 11 custom
    const uint32_t rail_tris = static_cast<uint32_t>(all.size() - before_rails);
    {  // 0.8.3 (2026-12-08): drop non-finite / slivered triangles (clearance clipping of baked High layers makes
       // slivers; a zero-area triangle has no normal and is the suspect for the runtime's "Nonfinite grab query")
        static uint32_t last_dropped = ~0u;
        static ULONGLONG next_drop_log = 0;
        const uint32_t dropped = drop_degenerate(all, kinds);
        const ULONGLONG tnow = GetTickCount64();  // 0.8.6: at most one line per 30 s (it varied 25-41 every push)
        if (dropped != last_dropped && (dropped || last_dropped != ~0u) && tnow >= next_drop_log) {
            next_drop_log = tnow + 30000;
            LOGI("host world: %u degenerate triangles dropped before the push (area < 1 mm^2, an edge < 1 mm or "
                 "non-finite)", dropped);
            last_dropped = dropped;
        }
    }
    rails::audit_push(all, kinds);  // 0.8.1: emitted rails vs the runtime's lip / burial rules (+ dump on request)
    if (kinds.size() == all.size())
        for (size_t i = 0; i < all.size(); ++i)
            if (kinds[i] == 21 && g_live_bounds_on) all[i].material |= 0x80000000u;  // 2026-12-11: tiles the runtime may replace (see above)
            else if (kinds[i] == kStaticMoverKind || kinds[i] == kGtaFloorKind) all[i].material |= 0x40000000u;  // 2026-12-11 bridge-static: rebuilt at once
    // 0.8.0: same set as the last push -> nothing to send (urgent pushes always go: the fall guard counts them)
    const uint64_t h = hash_tris(all);
    if (h == g_push_hash) dynamic::static_sent(c.static_sig, g->push_count);  // the runtime already has this set
    g_push.compose_us += static_cast<double>(perf::now() - tc0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    // 0.8.5 (PORT.md section 27): the view gets every composed set that differs from its copy (also when the push
    // itself is skipped as "same": 0.8.4 copied only on a changed push with the toggle on, so the view stayed empty
    // or stale, and aim select / bake views had no triangles at all)
    if (!g_aim_only && cview::want_tris(h)) cview::publish_tris(all, kinds, h);  // 2026-12-09 dynobj: aim only
    if (view_req && h == g_push_hash) return;
    g_push_pending = false;
    if (!urgent && h == g_push_hash) {
        ++g_push.same;
        g_push_last_ms = now_ms;
        return;
    }
    uint32_t queued = 0;
    const SvVec3 centre{s.cx, s.cy, s.cz};
    const uint32_t gen = ++g->push_count;
    const int64_t ts0 = perf::now();
    auto f = [&] { queued = r.set_host_world(r.rt, all.data(), static_cast<uint32_t>(all.size()), centre, gen); };
    if (!guarded(f)) return runtime_fault("sv_set_host_world");
    g_push.send_us += static_cast<double>(perf::now() - ts0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    ++g_push.sent;
    g_push.last_tris = static_cast<uint32_t>(all.size());
    g_push.last_baked = c.baked_tris;
    g_push.last_bake_dropped = c.bake_dropped;
    g_push_hash = h;
    g_push_last_ms = now_ms;
    walls::note_push(static_cast<uint32_t>(all.size()), c.wall_tris, queued);
    if (queued) dynamic::static_sent(c.static_sig, gen);  // 2026-12-11 bridge-static: the handover waits for this build
    {  // 2026-12-11 live stats: the last push of the second
        stats::Rec& sr = stats::cur();
        sr.push_gen = gen, sr.push_why = why, sr.push_tris = static_cast<uint32_t>(all.size());
        sr.push_hf = static_cast<uint32_t>(c.coarse_kept), sr.push_fine = c.fine_tris, sr.push_baked = c.baked_tris;
        sr.push_walls = c.wall_tris, sr.push_rails = rail_tris;
    }
    LOGI("host world push %u (%s)%s: sv_set_host_world(%zu triangles = %zu heightfield g%u (%u covered by fine cells left "
         "out) + %u fine + %u baked (%u live triangles under baked cells left out) + %u walls + %u rails + %u marker "
         "tile + %u patch) -> %u | rail clearance: %u triangles clipped (%+lld net) | under the skater (%.1f, %.1f): %s "
         "(z %.2f)",
         gen, why, autocoll::on() ? "" : " [AUTO COLLISION OFF]", all.size(), c.coarse_kept, c.generation, c.coarse_dropped, c.fine_tris, c.baked_tris, c.bake_dropped,
         c.wall_tris, rail_tris, c.marker_tris, c.patch_tris, queued, clear_hits, static_cast<long long>(clear_delta), c.qx,
         c.qy, c.under, c.under_z);
}

// 2026-12-09 clearfast: each tick, before any push request: finishes the push whose clearance ran on the job thread.
void push_poll() {
    uint32_t hits = 0;
    const int st = rails::clear_poll(g_push_all, g_push_kinds, hits);
    if (st == 0) return;
    const PushCtx c = g_pctx;
    if (st > 0) {
        perf::Scope ps(perf::kPush);
        push_finish(c, hits);
    } else {  // the rails changed while it ran: compose again with the new set (same reason, same urgency)
        ++g_push_stale;
        g_push_after = c.why;
    }
    if (g_push_after) {
        const char* w = g_push_after;
        g_push_after = nullptr;
        push_host_world(w);
    }
}

void sample_finish() {
    Sampler& s = g->smp;
    const int n = s.n;
    const float half = (n - 1) * s.step * 0.5f;
    auto P = [&](int i, int j) {
        return SvVec3{s.cx - half + i * s.step, s.cy - half + j * s.step, s.h[static_cast<size_t>(j) * n + i]};
    };
    uint32_t ok = 0, fail = 0, skipped = 0, skipped_dz = 0, dz_near = 0;
    float nearest_dz = INFINITY, max_slope = 0;
    float zmin = INFINITY, zmax = -INFINITY;
    for (float z : s.h) {
        if (std::isfinite(z)) {
            ++ok;
            zmin = std::min(zmin, z);
            zmax = std::max(zmax, z);
        } else {
            ++fail;
        }
    }
    s.tris.clear();
    s.tris.reserve(static_cast<size_t>(n - 1) * (n - 1) * 2);
    for (int j = 0; j + 1 < n; ++j) {
        for (int i = 0; i + 1 < n; ++i) {
            const SvVec3 a = P(i, j), b = P(i + 1, j), c = P(i + 1, j + 1), d = P(i, j + 1);
            if (!std::isfinite(a.z) || !std::isfinite(b.z) || !std::isfinite(c.z) || !std::isfinite(d.z)) {
                ++skipped;
                continue;
            }
            const float lo = std::min(std::min(a.z, b.z), std::min(c.z, d.z));
            const float hi = std::max(std::max(a.z, b.z), std::max(c.z, d.z));
            if (hi - lo > g->cfg.max_cell_dz) {
                ++skipped;
                // 0.6.0 diagnostics: holes from steep cells (ramps, quarter pipes, walls) near the skater
                ++skipped_dz;
                const float mx = (a.x + c.x) * 0.5f - s.sk_x, my = (a.y + c.y) * 0.5f - s.sk_y;
                const float dist = std::hypot(mx, my);
                nearest_dz = std::min(nearest_dz, dist);
                if (dist <= 12.0f) ++dz_near;
                continue;
            }
            max_slope = std::max(max_slope, std::atan((hi - lo) / s.step) * kRadToDeg);
            // Counterclockwise seen from above (+Z): up-facing, as GTA's floors (SK8V coords.rs keeps the winding).
            s.tris.push_back({a, b, c, 0});
            s.tris.push_back({a, c, d, 0});
        }
    }
    s.have = true;
    s.fh = s.h;  // 0.7.1
    s.fx0 = s.cx - half;
    s.fy0 = s.cy - half;
    s.fstep = s.step;
    s.fn = n;
    s.last_cx = s.cx;
    s.last_cy = s.cy;
    s.last_ok = ok;
    s.last_fail = fail;
    s.last_tris = static_cast<uint32_t>(s.tris.size());
    s.last_skipped_cells = skipped;
    s.st = SampleState::idle;
    LOGI("sample g%u done in %llu ms / %llu ticks: %u probes ok, %u failed; %u triangles (%u cells skipped: probe "
         "failed or corner dz > %.1f m); ground z %.2f..%.2f",
         s.generation, GetTickCount64() - s.t0, static_cast<unsigned long long>(s.ticks), ok, fail, s.last_tris,
         skipped, g->cfg.max_cell_dz, ok ? zmin : NAN, ok ? zmax : NAN);
    LOGI("sample g%u cells: %u skipped for dz > %.1f m (%u within 12 m of the player, nearest %.1f m), %u for failed "
         "probes; steepest kept cell %.0f deg (corner dz over one step)",
         s.generation, skipped_dz, g->cfg.max_cell_dz, dz_near, std::isfinite(nearest_dz) ? nearest_dz : -1.0f,
         skipped - skipped_dz, max_slope);
    // Read back: the grid point nearest the centre against the player's own Z (feet ~ origin - ped height).
    const int mid = n / 2;
    const float hz = s.h[static_cast<size_t>(mid) * n + mid];
    LOGI("sample g%u readback: ground under the centre z %.2f, player origin z %.2f, origin above ground %.2f m",
         s.generation, hz, s.cz, s.cz - hz);
    Runtime& r = g->run;
    if (!r.live()) {
        LOGI("sample g%u kept in the plugin (%s); %zu triangles ready for sv_set_host_world", s.generation,
             r.rt ? "runtime faulted" : "layer mode, no runtime", s.tris.size());
        return;
    }
    if (!r.set_host_world) {
        LOGW("sample g%u: runtime has no sv_set_host_world (build the gta6-port runtime)", s.generation);
        return;
    }
    push_host_world("sample");
    s.readback_at = GetTickCount64() + 4000;
}

void sample_tick() {
    Sampler& s = g->smp;
    const ULONGLONG now = GetTickCount64();
    if (s.st == SampleState::probing) {
        ++s.ticks;
        const size_t total = s.h.size();
        const float half = (s.n - 1) * s.step * 0.5f;
        const bool follow = g->cfg.sampler_follow && s.order.size() == total;
        const int m = s.n / 2;
        for (uint32_t k = 0; k < g->cfg.sampler_budget && s.next < total; ++k, ++s.next) {
            const size_t at = follow ? s.order[s.next] : s.next;
            const int i = static_cast<int>(at % s.n), j = static_cast<int>(at / s.n);
            float st = s.start_z;
            if (follow && (i != m || j != m)) {
                // 0.6.0: start above the inward neighbour's ground (+ its rise, to follow ramps up)
                auto sg = [](int v) { return (v > 0) - (v < 0); };
                const int ii = i - sg(i - m), jj = j - sg(j - m);
                const size_t in = static_cast<size_t>(jj) * s.n + ii;
                const float zin = s.h[in];
                if (std::isfinite(zin)) {
                    float rise = 0;
                    if (ii != m || jj != m) {
                        const float zin2 = s.h[static_cast<size_t>(jj - sg(jj - m)) * s.n + (ii - sg(ii - m))];
                        if (std::isfinite(zin2)) rise = std::clamp(zin - zin2, 0.0f, 6.0f);
                    }
                    st = zin + rise + g->cfg.follow_up;
                } else if (std::isfinite(s.starts[in])) {
                    st = s.starts[in];
                }
            }
            s.starts[at] = st;
            float z = NAN;
            if (ground_probe(s.cx - half + i * s.step, s.cy - half + j * s.step, st, z, nullptr) && z <= st + 0.01f)
                s.h[at] = z;
        }
        if (s.next >= total) sample_finish();
        return;
    }
    // sv_ground_at readback, a few seconds after a push (the worker builds the area off-thread).
    Runtime& r = g->run;
    if (s.readback_at && now >= s.readback_at) {
        s.readback_at = 0;
        if (r.live() && r.ground_at) {
            const vise::NativeHandle ped = player_ped();
            const vise::Vec3 at = coords(ped);
            SvGround gr{};
            gr.size = sizeof(gr);
            const SvVec3 q{at.x, at.y, at.z};
            uint32_t got = 0;
            auto f = [&] { got = r.ground_at(r.rt, &q, 10.0f, &gr); };
            if (!guarded(f)) return runtime_fault("sv_ground_at");
            LOGI("runtime readback: sv_ground_at(player %.1f, %.1f, %.1f) -> %u, height %.2f normal (%.2f, %.2f, %.2f)",
                 at.x, at.y, at.z, got, gr.height, gr.normal.x, gr.normal.y, gr.normal.z);
        }
    }
    // With a runtime: resample when the player drifts from the last centre.
    if (r.live() && g->cfg.auto_sample) {
        const vise::NativeHandle ped = player_ped();
        const vise::Vec3 at = coords(ped);
        if (!std::isfinite(at.x + at.y)) return;
        if (g->guard.falling) return;  // 0.6.0: never resample around a skater falling below the world
        const float dx = at.x - s.last_cx, dy = at.y - s.last_cy;
        if (!s.have || dx * dx + dy * dy > g->cfg.recentre * g->cfg.recentre) sample_begin(s.have ? "drift" : "first");
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 3. player hold / release
// ---------------------------------------------------------------------------------------------------------------

// 2026-12-10 (user): Debug "GTA ped" skating / walking collision for the current Skate state
bool ped_coll_want() {
    return !rideclip::flight.on && g->hold.for_skate && diagcoll::on(diagcoll::kPed, diagcoll::mode_of(g->life_have ? g->life.skate_state : 0));
}

void apply_hold(const vise::NativeHandle& ped, bool hold) {
    Hold& h = g->hold;
    ent_set_bool(nh::FREEZE_ENTITY_POSITION, ped, hold ? true : h.was_frozen,
                 "FREEZE_ENTITY_POSITION");
    // 2026-12-09 (user): Debug GTA ped collision (off = SK8V's held ped without collision)
    h.ped_coll = hold && ped_coll_want();
    set_collision(ped, hold ? h.ped_coll : !h.was_coll_disabled);
    ent_set_bool(nh::SET_ENTITY_HAS_GRAVITY, ped, !hold, "SET_ENTITY_HAS_GRAVITY");
    // No CAN_PED_RAGDOLL getter in 1.0.2.1's table: released = ragdoll allowed (the player's normal state).
    ent_set_bool(nh::SET_PED_CAN_RAGDOLL, ped, !hold, "SET_PED_CAN_RAGDOLL");
}

bool hold_player(bool for_skate) {
    Hold& h = g->hold;
    if (h.held) {
        LOGI("hold: already held");
        return true;
    }
    const vise::NativeHandle ped = player_ped();
    if (const char* why = blocked(ped)) {
        LOGW("hold refused: %s", why);
        return false;
    }
    h.ped = ped;
    h.verify_until = 0;
    // 2026-12-11 stuck on foot: a freeze / collision-off found here is a leftover (a release that didn't take, then
    // carried on by every later hold and the park teleport); only the park editor freezes the player on purpose.
    const bool fz0 = frozen(ped), cd0 = coll_disabled(ped);
    h.was_frozen = fz0 && forge::active();
    h.was_coll_disabled = cd0 && forge::active();
    if (fz0 != h.was_frozen || cd0 != h.was_coll_disabled)
        LOGW("hold: player found frozen=%d collisionDisabled=%d with no park editor: a leftover, released to normal "
             "(unfrozen, collision on) at the end", fz0 ? 1 : 0, cd0 ? 1 : 0);
    h.at = coords(ped);
    h.for_skate = for_skate;  // 2026-12-09 anim-review: before apply_hold (it reads for_skate)
    apply_hold(ped, true);
    h.held = true;
    h.corrections = 0;
    h.check_at = GetTickCount64() + 1000;
    h.enforce_at = GetTickCount64() + 500;
    const bool fz = frozen(ped), cd = coll_disabled(ped);
    LOGI("hold%s: ped %016llX:%016llX at (%.2f, %.2f, %.2f); before frozen=%d collisionDisabled=%d; now frozen=%d "
         "collisionDisabled=%d",
         for_skate ? " (skate)" : " (test)", static_cast<unsigned long long>(ped.lo),
         static_cast<unsigned long long>(ped.hi), h.at.x, h.at.y, h.at.z, h.was_frozen ? 1 : 0,
         h.was_coll_disabled ? 1 : 0, fz ? 1 : 0, cd ? 1 : 0);
    if (!fz || cd == h.ped_coll) LOGW(
        "hold readback: frozen=%d collisionDisabled=%d (expected 1, %d)", fz ? 1 : 0, cd ? 1 : 0, h.ped_coll ? 0 : 1);
    return true;
}

void release_player(const char* why) {
    Hold& h = g->hold;
    if (!h.held) {
        LOGI("release (%s): nothing held", why);
        return;
    }
    h.held = false;
    if (!exists(h.ped)) {
        LOGW("release (%s): the held ped no longer exists", why);
        return;
    }
    apply_hold(h.ped, false);
    const bool fz = frozen(h.ped), cd = coll_disabled(h.ped);
    LOGI("release (%s): frozen=%d collisionDisabled=%d (restored to %d / %d); %u re-asserts while held", why,
         fz ? 1 : 0, cd ? 1 : 0, h.was_frozen ? 1 : 0, h.was_coll_disabled ? 1 : 0, h.corrections);
    // 2026-12-11 stuck on foot: a release under the map read back frozen=1 collisionDisabled=1; re-check from the tick.
    // Only a release that didn't take is redone: a freeze / collision change appearing after a good readback is someone
    // else's (world_labels free camera, the engine) and is only logged.
    h.rel_bad = fz != h.was_frozen || cd != h.was_coll_disabled;
    h.rel_fz = fz;
    h.rel_cd = cd;
    h.verify_until = GetTickCount64() + 5000;  // long enough to log when an engine-side collision-off clears
    h.verify_next = 0;
    h.verify_fixes = 0;
}

// Redoes a release that didn't read back (skipped during a park teleport, which freezes on purpose); logs later changes.
void release_verify() {
    Hold& h = g->hold;
    const ULONGLONG now = GetTickCount64();
    if (!h.verify_until || now < h.verify_next || skate_ui::park_busy() || forge::active()) return;
    h.verify_next = now + 250;
    if (!same(player_ped(), h.ped) || !exists(h.ped)) {
        h.verify_until = 0;
        return;
    }
    const bool fz = frozen(h.ped), cd = coll_disabled(h.ped);
    const bool off = fz != h.was_frozen || cd != h.was_coll_disabled;
    if (off && h.rel_bad) {
        apply_hold(h.ped, false);
        ++h.verify_fixes;
        LOGW("release check: frozen=%d collisionDisabled=%d (want %d / %d): released again -> readback %d / %d", fz ? 1 : 0,
             cd ? 1 : 0, h.was_frozen ? 1 : 0, h.was_coll_disabled ? 1 : 0, frozen(h.ped) ? 1 : 0,
             coll_disabled(h.ped) ? 1 : 0);
    } else if (fz != h.rel_fz || cd != h.rel_cd) {
        LOGI("release check: frozen=%d collisionDisabled=%d after a good release readback: changed by someone else, "
             "left alone", fz ? 1 : 0, cd ? 1 : 0);
    }
    if (!off) h.rel_bad = false;  // took: anything after this is not ours to undo
    h.rel_fz = fz;
    h.rel_cd = cd;
    if (now >= h.verify_until) {
        LOGI("release check done: frozen=%d collisionDisabled=%d, %u re-releases", fz ? 1 : 0, cd ? 1 : 0,
             h.verify_fixes);
        h.verify_until = 0;
    }
}

void hold_tick() {
    Hold& h = g->hold;
    if (!h.held) {
        release_verify();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    const vise::NativeHandle ped = player_ped();
    if (!same(ped, h.ped)) {
        LOGW("hold: the player ped changed (character swap?): releasing the old one");
        release_player("player changed");
        if (g->skate != SkateState::off) g->reqs.fetch_or(kRStop);
        return;
    }
    const bool was = h.ped_coll, want = ped_coll_want();  // 2026-12-10 (user): switches on a skating / walking change
    if (now >= h.enforce_at || want != was) {  // SK8V EnforceHeldPed: tasks may give the ped its collision back
        h.enforce_at = now + 500;
        if (want != was || coll_disabled(ped) == want || !frozen(ped)) {  // held ped always frozen (review S12)
            if (want == was) ++h.corrections;
            apply_hold(ped, true);
        }
        if (want != was)
            LOGI("Debug: GTA ped collision -> %s (%s); readback collisionDisabled=%d", want ? "on" : "off",
                 diagcoll::mode_name(diagcoll::mode_of(g->life_have ? g->life.skate_state : 0)),
                 coll_disabled(ped) ? 1 : 0);
    }
    if (h.check_at && now >= h.check_at) {
        h.check_at = 0;
        const vise::Vec3 at = coords(ped);
        const float dx = at.x - h.at.x, dy = at.y - h.at.y, dz = at.z - h.at.z;
        float gz = NAN;
        const bool gok = ground_probe(at.x, at.y, at.z + 1.0f, gz, nullptr);
        LOGI("hold readback after 1 s: moved %.3f m (%.3f, %.3f, %.3f), frozen=%d collisionDisabled=%d; ground z %.2f "
             "(%s): ped origin %.2f m above ground (ini ped_z_offset=%.2f)",
             std::sqrt(dx * dx + dy * dy + dz * dz), dx, dy, dz, frozen(ped) ? 1 : 0, coll_disabled(ped) ? 1 : 0, gz,
             gok ? "ok" : "probe failed", at.z - gz, g->cfg.ped_z_offset);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 4. controls, 5. camera
// ---------------------------------------------------------------------------------------------------------------

// 2026-12-08: the suppressed set (every on-foot action in the game's action table, pause / frontend kept) lives in
// controls.cpp; the camera (Skate 3's runtime camera, else a host chase camera, on by default) in camera.cpp.
namespace gun {
float face_aim(float board_hdg, float dt);  // 2026-12-10: root yaw offset toward the aim while aiming (radians)
extern bool aiming;
void set_aim(bool on, const char* why);
}
void suppress_controls(bool with_look) {
    (void)with_look;  // look (right stick) is always in the set now
    // 2026-12-10 experiment (RE note 3c, #2): ini gun_free_controls=1 leaves every GTA action enabled while aiming
    if (camera::g_yield.load() && g_gun_free.load()) return;
    controls::suppress();
}

void cam_update(const SvOutput& o) { camera::update(o); }

void cam_off() { camera::off("stop"); }

// ---------------------------------------------------------------------------------------------------------------
// 6. runtime driver
// ---------------------------------------------------------------------------------------------------------------


float step_dt() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    float wall = 0.0f;
    if (g->qpc_last.QuadPart && g->qpc_freq.QuadPart)
        wall = static_cast<float>(now.QuadPart - g->qpc_last.QuadPart) / static_cast<float>(g->qpc_freq.QuadPart);
    g->qpc_last = now;
    vise::NativeCall c;
    const float frame = nat(nh::GET_FRAME_TIME, c, "GET_FRAME_TIME") ? c.return_f32(0) : 0.0f;
    g->last_frame_dt = frame;
    g->last_wall_dt = wall;
    float dt = g->cfg.dt_wall ? wall : frame;
    // The game in slow motion (its hold menus): so is Skate. Three frames in a row, since one hitch looks the same.
    static int slow = 0;
    slow = hold_menu::slowed(frame, wall) ? slow + 1 : 0;
    if (slow >= 3) dt = frame;
    if (!std::isfinite(dt) || dt < 0.0f || dt > 0.25f) dt = std::isfinite(frame) && frame > 0 && frame < 0.25f ? frame : 0.0f;
    return dt;
}

// 0.8.3 (2026-12-08): the runtime's worker thread exits on any error (status ERROR, e.g. "Nonfinite grab query") and
// nothing in the runtime clears it: every later start was refused until a game restart. Destroy the dead handle and
// create a new one (it loads again: LOADING -> READY); a start asked meanwhile runs once it is READY.
void recover_runtime(const char* why) {
    Plugin& p = *g;
    Runtime& r = p.run;
    if (!r.rt || r.faulted || !r.destroy || !r.create) return;
    ++r.recoveries;
    LOGW("runtime recovery %u (%s): status ERROR '%s': the worker has exited; sv_destroy + sv_create", r.recoveries,
         why, rt_status_text().c_str());
    trick_hud::bind(nullptr, nullptr);
    audio_out::shutdown();
    void* old = r.rt;
    r.rt = nullptr;
    auto f = [&] { r.destroy(old); };
    if (!guarded(f)) {
        r.faulted = true;
        LOGW("runtime recovery: sv_destroy faulted: runtime off until restart");
        return;
    }
    create_runtime(p);
    if (r.live()) trick_hud::bind(r.mod, r.rt);
    audio_out::start(p.host, p.ini_path, p.bin_dir, r.mod, r.live() ? r.rt : nullptr);
    pose::runtime_recreated();
    g_push_hash = 0;  // the new runtime has no host world: send the next one even if unchanged
    g_push_pending = true;
    LOGI("runtime recovery %u: new handle %p (loading; a start runs once it is READY)", r.recoveries, r.rt);
}

bool g_foot_marker_trip = false;     // on foot back to a marker far away: a teleport that leaves the board in her hand
std::atomic<int> g_marker_pick{0};  // from Leonida's wheel (MODS tab, or LB + D-pad while it is up): 1 place, 2 return
std::atomic<bool> g_weapon_pick{false};  // RT, or the MODS tab of Leonida's wheel: the board she carries becomes the weapon
void VISE_CALL on_wheel_pick(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string_view s(payload.data ? payload.data : "", payload.data ? payload.len : 0);
    if (s.find("skate_marker_place") != s.npos) g_marker_pick = 1;
    if (s.find("skate_marker_return") != s.npos) g_marker_pick = 2;
    if (s.find("skate_board_weapon") != s.npos) g_weapon_pick = true;
}
bool g_goto_teleported = false;  // 2026-12-09: set when the marker return lands (ends the synthetic go-to hold)

// The camera, the held player, the pose and what else belongs to being on the board: Leonida has her again.
void ride_over(const char* why) {
    { transition::Scope ts("stop.camera_off"); cam_off(); }
    { transition::Scope ts("stop.release_player"); release_player(why); }
    // 0.5.0: hint / menu down, marker tracking reset
    {
        transition::Scope ts("stop.ui_marker");
        skate_ui::hint_clear("stop");
        skate_ui::menu_close("skating stopped");
        marker::on_inactive();
    }
    { transition::Scope ts("stop.cloth"); cloth::on_stop(player_ped()); }  // 0.8.8: props visible again
    secmo::on_stop();  // 2026-12-09 anim-review: diag state reset
    ainj::on_stop();   // 2026-12-09 anim-inject: hook placement off, ride summary
    garments::on_stop();  // 2026-12-09 garments: ride summary
}

// put_away (2026-12-09 lifecycle): the user's stop (LB + d-pad right / menu). In a lifecycle session the board is
// put away (hidden, kept) instead of dropped on the ground; every other stop (bail, fall guard, error) leaves it to
// board_on_stop as before.
void stop_skating(const char* why, bool put_away = false, bool board_rolls = false) {  // board_rolls: Skate goes on with the board alone
    rideclip::flight={};
    rideclip::clear();
    photo_guard::live={};
    if (g->skate == SkateState::off) {
        LOGI("stop (%s): not skating", why);
        return;
    }
    const bool stow = put_away && g->life_session;  // 2026-12-09 lifecycle
    if (stow)
        LOGI("stop (%s): put away (lifecycle %s, board %s, Skate state %s, output state '%s')", why,
             g->life_have ? life_phase_name(g->life.phase) : "?",
             g->life_have ? possession_name(g->life.board_possession) : "?",
             g->life_have ? skate_state_name(g->life.skate_state) : "?", g->out.state_utf8);
    g->life_session = false;
    // 2026-12-09 transition: timing window + per-step scopes (PORT.md section 33)
    transition::begin("stop");
    Runtime& r = g->run;
    if (r.live() && !board_rolls) {
        transition::Scope ts("stop.sv_deactivate");
        uint32_t ok = 0;
        auto f = [&] { ok = r.deactivate(r.rt); };
        if (!guarded(f)) runtime_fault("sv_deactivate");
        LOGI("stop (%s): sv_deactivate -> %u", why, ok);
    }
    g->skate = SkateState::off;
    if (gun::aiming) {  // 2026-12-10 review H4 / D16: end the aim before the camera and the release
        gun::set_aim(false, "skating stopped");
        // while aiming only the entity matrix moved: one native placement at the last skater position (as skate_tick
        // placed it), so physics / the collider are not left at the aim-start position when the ped is released
        const vise::NativeHandle ped = player_ped();
        const SvVec3& sp = g->out.skater_position;
        const vise::Vec3 at{sp.x, sp.y, sp.z + g->cfg.ped_z_offset};
        const float h = heading_rad(ped);
        if (std::isfinite(at.x + at.y + at.z + h)) {
            place_ped(ped, at);
            set_heading(ped, h);
        }
    }
    {
        transition::Scope ts("stop.board");
        if (board_rolls) {}
        else if (stow) board::on_put_away(why);  // 2026-12-09 lifecycle: hidden, kept (no ground drop)
        else board::on_stop(why);
    }
    ride_over(why);
    // 2026-12-09 transition end
}

// why / on_board (2026-12-09 lifecycle): on_board = true skips sv_lifecycle_enter (the fall guard's restart keeps the
// rider on the board); otherwise ini lifecycle=1 starts off the board with the board in hand.
// 2026-12-09 lifecycle: the bail remount's raised spot (car roof / ledge): the start's ground z for the next start only
// (GTA's ground probe under the ped finds the map ground below the car).
float g_start_z_override = NAN;
float g_start_heading = NAN;  // radians, the next start only: not the way she faces but the way she flies
struct AirStart {
    bool on = false;
    SvVec3 v{};
    ULONGLONG at = 0;
} g_air;  // started in the air: her speed there, for Skate's first moment

void start_skating(const char* why = "user", bool on_board = false) {
    Runtime& r = g->run;
    const float z_override = g_start_z_override;
    g_start_z_override = NAN;
    const float heading = std::exchange(g_start_heading, NAN);
    if (!r.mod || !r.error.empty()) {
        LOGW("start refused: runtime not loaded (%s)", r.error.empty() ? "no DLL" : r.error.c_str());
        return;
    }
    if (!r.rt) {
        LOGW("start refused: LAYER MODE (data_root empty or missing: no Skate simulation). Use Hold player (test) to "
             "test the hold.");
        return;
    }
    if (r.faulted) {
        LOGW("start refused: the runtime faulted earlier");
        return;
    }
    if (g->skate != SkateState::off) {
        LOGI("start: already %s", g->skate == SkateState::active ? "active" : "activating");
        return;
    }
    SvOutput o{};
    if (rt_output(o) && o.status == SV_STATUS_ERROR) recover_runtime("start asked");  // 0.8.3
    if (!rt_output(o) || (o.status != SV_STATUS_READY && o.status != SV_STATUS_ACTIVE)) {
        if (r.live() && o.status == SV_STATUS_LOADING) {
            r.start_pending_until = GetTickCount64() + 45000;
            LOGI("start: runtime loading (%s): starts as soon as it is READY (up to 45 s)", rt_status_text().c_str());
            return;
        }
        LOGW("start refused: runtime status %s (%s)", status_name(o.status), rt_status_text().c_str());
        return;
    }
    r.start_pending_until = 0;
    const vise::NativeHandle ped = player_ped();
    if (const char* blk = blocked(ped)) {
        LOGW("start refused (%s): %s", why, blk);
        return;
    }
    transition::begin("start");  // 2026-12-09 transition: timing window (PORT.md section 33)
    const vise::Vec3 at = coords(ped);
    float gz = NAN;
    if (!ground_probe(at.x, at.y, at.z + 1.0f, gz, nullptr)) gz = at.z - g->cfg.ped_z_offset;
    if (std::isfinite(z_override)) {  // 2026-12-09 lifecycle
        LOGI("start (%s): raised spot: ground z %.2f from the ped's feet (map ground probe %.2f)", why, z_override, gz);
        gz = z_override;
    }
    SvSpawn sp{};
    sp.size = sizeof(sp);
    sp.position = {at.x, at.y, gz};
    sp.heading_degrees = (std::isfinite(heading) ? heading : heading_rad(ped)) * kRadToDeg;  // Leonida radians -> SK8V degrees
    sp.aspect_ratio = g->cfg.aspect;
    if (g->smp.st == SampleState::idle && (!g->smp.have || std::hypot(at.x - g->smp.last_cx, at.y - g->smp.last_cy) > 8.0f))
        sample_begin("start");
    uint32_t ok = 0;
    // 2026-12-09 lifecycle: off the board, board in hand (sv_lifecycle_enter, same spawn and status rules); the old
    // on-board activation when lifecycle=0, the export is missing, on_board, or the enter is refused.
    const bool want_life = g->cfg.lifecycle && r.enter && !on_board;
    bool life = false;
    if (want_life) {
        if (g->life_have)
            LOGI("start (%s): lifecycle before enter: phase %s, prepared %u (preparing %u), working set centre (%.1f, "
                 "%.1f) %.1f m away",
                 why, life_phase_name(g->life.phase), g->life.prepared, g->life.preparing, g->life.collision_center.x,
                 g->life.collision_center.y,
                 std::hypot(g->life.collision_center.x - sp.position.x, g->life.collision_center.y - sp.position.y));
        auto fe = [&] { ok = r.enter(r.rt, &sp); };
        transition::Scope ts("start.sv_lifecycle_enter");
        if (!guarded(fe)) return runtime_fault("sv_lifecycle_enter");
        life = ok != 0;
        if (!life) LOGW("start (%s): sv_lifecycle_enter refused (%s): falling back to sv_request_activate", why,
                        rt_status_text().c_str());
    }
    auto f = [&] { ok = r.activate(r.rt, &sp); };
    if (!life) {
        transition::Scope ts("start.sv_request_activate");  // 2026-12-09 transition
        if (!guarded(f)) return runtime_fault("sv_request_activate");
    }
    g->life_session = life;
    // 0.7.1: what the runtime's world holds under the spawn point (0 = a hole: the skater falls at once)
    char rg[96] = "no sv_ground_at export";
    if (r.ground_at) {
        SvGround gr{};
        gr.size = sizeof(gr);
        const SvVec3 q{sp.position.x, sp.position.y, sp.position.z + 0.5f};
        uint32_t got = 0;
        auto fg = [&] { got = r.ground_at(r.rt, &q, 2.0f, &gr); };
        if (!guarded(fg)) return runtime_fault("sv_ground_at");
        if (got) std::snprintf(rg, sizeof(rg), "runtime ground under it z %.2f", gr.height);
        else std::snprintf(rg, sizeof(rg), "runtime ground under it: NONE (hole in the pushed world)");
    }
    LOGI("start (%s): %s(ground %.2f, %.2f, %.2f, heading %.1f deg) -> %u; %s", why,
         life ? "sv_lifecycle_enter" : "sv_request_activate", sp.position.x, sp.position.y, sp.position.z,
         sp.heading_degrees, ok, rg);  // 2026-12-09 lifecycle: which entry
    if (!ok) return;
    g->spawn_at = {sp.position.x, sp.position.y, sp.position.z};
    g->stale_skips = 0;
    g->old_fall.start();
    g->old_place.start();
    {
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_i32(-1);
        const vise::Vec3 v = nat(0x27306B56B7FA2D4Eull, c, "GET_ENTITY_VELOCITY") ? c.return_vec3(0) : vise::Vec3{};
        pose::start_moving(v.x, v.y, v.z);
    }
    bool held = false;
    {
        transition::Scope ts("start.hold_player");  // 2026-12-09 transition
        held = hold_player(true);
    }
    if (!held) {
        auto d = [&] { r.deactivate(r.rt); };
        if (!guarded(d)) runtime_fault("sv_deactivate");
        g->life_session = false;  // 2026-12-09 lifecycle
        return;
    }
    g->skate = SkateState::activating;
    g->skate_since = GetTickCount64();
    { transition::Scope ts("start.board"); board::on_start(); }  // 2026-12-09 transition
    // 2026-12-09 transition: the script camera is created now (not rendered) so a CREATE_CAMERA -1 is retried during
    // the activation ticks; the first ACTIVE frame applies the pose and renders it
    { transition::Scope ts("start.camera_prepare"); camera::prepare(); }
}

// 0.6.0 (2026-12-08) fall guard. While ACTIVE: every safe_every_s, a grounded state ("...Ground", not a wipeout) with
// the skater within 0.8 m of the ground under it stores a safe spot. Fell through = the skater more than
// fall_guard_depth_m below the ground probed from above (for 0.25 s), or falling (> 2 m/s down) with no ground within
// 3 m below for fall_guard_s once under the safe spot's floor (2026-12-11; rules in fall_guard_core.hpp). Then: stop (sv_deactivate), place the ped at the safe spot, resample there, and start
// again a few ticks later (the same start path as the menu: sv_request_activate on the ground under the player).
void world_wait_begin(const vise::Vec3& spot, const char* who);
const char* g_active_note = nullptr;  // 2026-12-11 teleport: log the arrival state on the next runtime ACTIVE

namespace rideprefs {
std::atomic<bool> unlimited{true};
bool airtime(){ return unlimited.load(); }
}
void fall_guard_tick(const SvOutput& o, float dt) {
    Guard& gd = g->guard;
    const ULONGLONG now = GetTickCount64();
    const SvVec3 p = o.skater_position;
    if (!g->cfg.fall_guard || !std::isfinite(p.x + p.y + p.z) || dt <= 0.0f) return;
    const char* st = o.state_utf8;
    const bool grounded_state = std::strstr(st, "Ground") && !std::strstr(st, "Wipeout") && !std::strstr(st, "Bail");
    if (now >= gd.next_safe && grounded_state) {
        gd.next_safe = now + static_cast<ULONGLONG>(g->cfg.safe_every_s * 1000.0f);
        float gz = NAN;
        if (ground_probe(p.x, p.y, p.z + 1.0f, gz, nullptr) && p.z - gz > -0.3f && p.z - gz < 0.8f) {
            if (!gd.have_safe) LOGI("safeguard: first safe spot (%.2f, %.2f, %.2f) state '%s'", p.x, p.y, gz, st);
            gd.have_safe = true;
            gd.safe = {p.x, p.y, gz};
            gd.floor_top = gz;
            gd.safe_heading = o.skater_heading_degrees;
        }
    }
    // Floor within 3 m under the skater (GTA's own collision)?
    float under = NAN;
    const bool floor_near = ground_probe(p.x, p.y, p.z + 0.5f, under, nullptr) && under > p.z - 3.0f;
    // Below the ground: probe from above the skater and above the safe spot; counts only with no floor under the
    // skater (a ceiling / bridge deck above a skater on a real floor is not a fall).
    const float from = std::max(p.z, gd.have_safe ? gd.safe.z : p.z) + 3.0f;
    float above = NAN;
    if (floor_near || !ground_probe(p.x, p.y, from, above, nullptr)) above = NAN;
    const bool fire = fallguard::step(gd, p.z, dt, floor_near, under, above, gd.have_safe ? gd.safe.z : NAN,
                                      g->cfg.fall_depth, g->cfg.fall_s, rideprefs::airtime());
    if (now < gd.cooldown_until || gd.wait) return;
    if (!fire) return;
    if (!gd.have_safe) {
        static ULONGLONG next = 0;
        if (now >= next) {
            next = now + 5000;
            LOGW("safeguard: fell through at (%.2f, %.2f, %.2f) (ground above %.2f, %.1f s without floor) but no safe "
                 "spot stored yet",
                 p.x, p.y, p.z, above, gd.nofloor_s);
        }
        return;
    }
    ++gd.respawns;
    LOGW("safeguard: fell through at (%.2f, %.2f, %.2f) state '%s' (%s: ground above %.2f, %.2f s below / %.2f s "
         "falling with no floor in 3 m) -> respawn at (%.2f, %.2f, %.2f) heading %.1f deg (#%u)",
         p.x, p.y, p.z, st, gd.below_s > 0.25f ? "below the ground" : "free fall", above, gd.below_s, gd.nofloor_s,
         gd.safe.x, gd.safe.y, gd.safe.z, gd.safe_heading, gd.respawns);
    const vise::Vec3 safe = gd.safe;
    const float heading = gd.safe_heading;
    stop_skating("safeguard: fell through");
    const vise::NativeHandle ped = player_ped();
    place_ped(ped, {safe.x, safe.y, safe.z + g->cfg.ped_z_offset});
    set_heading(ped, wrap_pi((heading + 180.0f) * kDegToRad));
    const vise::Vec3 rb = coords(ped);
    world_wait_begin(safe, "safeguard");
    LOGI("safeguard: ped placed, readback (%.2f, %.2f, %.2f); resampling coarse g%u + fine grid there; restart once the "
         "coarse cell, the fine cell and the runtime's ground under the spot are valid (at most %.0f s)",
         rb.x, rb.y, rb.z, g->smp.generation, g->cfg.restart_wait_s);
}

// 0.7.1 / 2026-12-11 teleport: resample the host world around `spot` (a ground point) and start skating on the board
// there once respawn_world_valid holds (fall_guard_restart_tick). who = "safeguard" (fall guard) or "teleport".
void world_wait_begin(const vise::Vec3& spot, const char* who) {
    Guard& gd = g->guard;
    const ULONGLONG now = GetTickCount64();
    sample_begin(who, &spot, spot.z + g->cfg.follow_up);
    fine::force_pass(spot.x, spot.y, spot.z);  // 0.7.1: the fine grid re-probes around the spot from the safe ground
    gd.who = who;
    gd.wait = true;
    gd.spot = spot;
    if (std::strcmp(who, "teleport") == 0) {  // the guard counts from the destination, not the floor left behind
        gd.have_safe = true;
        gd.safe = spot;
        gd.floor_top = spot.z;
    }
    gd.wait_t0 = now;
    gd.next_check = now + 250;
    gd.next_wait_log = now + 2000;
    gd.wait_gen = g->smp.generation;
    gd.pushes_seen = g->push_count;
    gd.next_push = now + 1500;
    gd.last_miss.clear();
    gd.below_s = gd.nofloor_s = 0;
    gd.prev_z = NAN;
    gd.falling = false;
    gd.cooldown_until = now + 4000;
}

// 0.7.1: the world under the respawn spot is valid when (1) the respawn's coarse sample is done and its cell under the
// spot is within 1 m of the safe ground, (2) the fine grid (if on) is idle and its cell under the spot is covered and
// within 1 m (a fine pass that left it empty is fine too: the coarse cell is kept there now), (3) a host world push
// happened after both, and the runtime's sv_ground_at from 0.5 m above the spot finds ground within 0.6 m of it.
// `miss` names the first condition that fails.
bool respawn_world_valid(const Guard& gd, std::string& miss, float& cz, float& fz, float& rz) {
    char b[200];
    cz = fz = rz = NAN;
    const Sampler& s = g->smp;
    if (s.st == SampleState::probing || s.generation < gd.wait_gen || !s.have) return miss = "coarse sample running", false;
    if (!coarse_ground_at(gd.spot.x, gd.spot.y, cz)) return miss = "coarse cell under the spot: no ground", false;
    if (std::fabs(cz - gd.spot.z) > 1.0f) {
        std::snprintf(b, sizeof(b), "coarse cell under the spot at z %.2f (safe ground %.2f)", cz, gd.spot.z);
        return miss = b, false;
    }
    if (fine::enabled()) {
        if (fine::busy()) return miss = "fine pass running", false;
        if (fine::covered_at(gd.spot.x, gd.spot.y, fz) && std::fabs(fz - gd.spot.z) > 1.0f) {
            std::snprintf(b, sizeof(b), "fine cell under the spot at z %.2f (safe ground %.2f)", fz, gd.spot.z);
            return miss = b, false;
        }
    }
    Runtime& r = g->run;
    if (!r.live()) return miss = "runtime not live", false;
    if (!r.ground_at) return true;  // no readback export: the plugin-side checks must do
    SvGround gr{};
    gr.size = sizeof(gr);
    const SvVec3 q{gd.spot.x, gd.spot.y, gd.spot.z + 0.5f};
    uint32_t got = 0;
    auto f = [&] { got = r.ground_at(r.rt, &q, 2.0f, &gr); };
    if (!guarded(f)) return runtime_fault("sv_ground_at"), miss = "sv_ground_at faulted", false;
    if (!got) return miss = "runtime sv_ground_at: no ground under the spot (world not built / hole)", false;
    rz = gr.height;
    if (std::fabs(gr.height - gd.spot.z) > 0.6f) {
        std::snprintf(b, sizeof(b), "runtime ground under the spot at z %.2f (safe ground %.2f)", gr.height, gd.spot.z);
        return miss = b, false;
    }
    return true;
}

// Called every tick: after a respawn, restarts skating once the world under the spot is valid.
void fall_guard_restart_tick() {
    Guard& gd = g->guard;
    if (g->skate == SkateState::off) gd.falling = false;
    if (!gd.wait) return;
    if (g->skate != SkateState::off) {
        gd.wait = false;
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (now < gd.next_check) return;
    gd.next_check = now + 250;
    std::string miss;
    float cz = NAN, fz = NAN, rz = NAN;
    const bool ok = respawn_world_valid(gd, miss, cz, fz, rz);
    if (ok) {
        gd.wait = false;
        LOGI("%s: world valid under the spot (%.2f, %.2f) after %llu ms: coarse z %.2f, fine z %.2f, runtime z %.2f "
             "(safe ground %.2f): restarting skating",
             gd.who, gd.spot.x, gd.spot.y, now - gd.wait_t0, cz, fz, rz, gd.spot.z);
        const bool tp = std::strcmp(gd.who, "teleport") == 0;
        start_skating(tp ? "teleport" : "safeguard restart", true);  // 2026-12-09 lifecycle: back on the board
        if (tp) g_active_note = g->skate != SkateState::off ? "teleport" : nullptr;
        return;
    }
    if (now - gd.wait_t0 > static_cast<ULONGLONG>(g->cfg.restart_wait_s * 1000.0f)) {
        gd.wait = false;
        LOGW("%s: NOT restarting: the world under the spot (%.2f, %.2f, %.2f) is still not valid after %.0f s (%s). "
             "You are on foot; start again from the menu / LB + d-pad right.",
             gd.who, gd.spot.x, gd.spot.y, gd.spot.z, g->cfg.restart_wait_s, miss.c_str());
        return;
    }
    if (miss != gd.last_miss || now >= gd.next_wait_log) {
        gd.next_wait_log = now + 2000;
        gd.last_miss = miss;
        LOGI("%s: waiting %llu ms before the restart: %s", gd.who, now - gd.wait_t0, miss.c_str());
    }
    // The plugin side is valid but the runtime has no ground there: if nothing was pushed for 1.5 s, push the current
    // world (coarse + fine as they are now) so the runtime builds it.
    if (miss.rfind("runtime", 0) == 0) {
        if (g->push_count != gd.pushes_seen) {
            gd.pushes_seen = g->push_count;
            gd.next_push = now + 1500;
        } else if (now >= gd.next_push) {
            gd.next_push = now + 1500;
            push_host_world("safeguard respawn check");
            gd.pushes_seen = g->push_count;
        }
    }
}

// ---- 2026-12-09 bail handoff (0.9.0-exp; PORT.md section 32) ------------------------------------------------------
// A runtime state starting with "Wipeout" (Skate 3's bail: the runtime's worker logs "bail tick=..." on that edge,
// worker.rs) or containing "Bail" hands the player to GTA physics: stop_skating (sv_deactivate; the hold is released =
// unfrozen, collision / gravity / ragdoll back on; the Skate camera off -> gameplay camera follows the ped; the board is
// left where it is, board_on_stop; the Skate pose stops with skating), _REQUEST_RAGDOLL_FOR_PED on the player and
// SET_ENTITY_VELOCITY = the skater's velocity (again once IS_PED_RAGDOLL is true). When the ped has settled
// (GET_ENTITY_SPEED < bail_settle_speed for bail_settle_ms, not ragdolled / getting up, on foot, standing on the ground)
// it remounts: the ground is resampled around the ped (sample_begin + fine::force_pass, as the fall guard and the marker
// return do) and start_skating runs once respawn_world_valid holds there. Aborts (stays on foot) on death, a vehicle, a
// character swap, a user start / stop / park teleport, or bail_max_ms. Not taken when the skater is under the GTA
// ground (that is the fall guard's case).
// 2026-12-09 lifecycle (PORT.md section 35): the remount fires once the ragdoll has ended and the get-up is over (on
// foot, not ragdolled, not getting up), however the player moves afterwards: the 0.9.0 "speed < 0.5 m/s for 700 ms"
// never held (vise.log 2026-12-09 bail #1: IS_PED_GETTING_UP stayed 1 for ~3 s after the ragdoll while the ped stood,
// then the player walked at 2-7 m/s until their own start chord cancelled the handoff at 7875 ms). A get-up flag that
// stays up longer than bail_getup_max_ms after the ragdoll counts as over. The spot is the ped's feet (origin -
// ped_z_offset): on the map ground as before, or above it (car roof / ledge: GTA's ground probe ignores the car), where
// the remount resamples and starts once the coarse pass there has finished. It starts through the lifecycle (standing,
// board in hand), as the start chord does; a user start during the handoff ends it without a warning.
// 2026-12-09 vehicle-ragdoll: by default (ini bail_handoff_on=vehicles) only a wipeout CAUSED BY A VEHICLE is handed
// to GTA. A wipeout counts as vehicle-caused when, between bail_vehicle_window_ms before its first Wipeout tick and now
// (the whole wipeout, plus bail_vehicle_defer_ms of grace for the contact read one tick after the state), the runtime
// reported a contact on a tracked body of kind 0 = vehicle (world_dynamic.cpp: sv_get_dynamic_hits record or
// sv_get_dynamic_impulses record) that is an impact, not a support / sliding contact: its normal (hit normal or J/|J|)
// is not mostly vertical (|n.z| <= bail_vehicle_top_nz: landing / standing / bailing on a roof or bonnet stays Skate's)
// AND either the closing speed along the normal |dot(v_skater - v_car, n)| (skater velocity of that tick or the tick
// before, the larger) >= bail_vehicle_min_closing m/s, or the impulse |J| >= bail_vehicle_min_ns N s. Grinding along a
// car's edge (tangential), skitching (same velocity) and riding a moving roof (vertical normal) do not count; a car
// driving into a grinding skater or the skater riding into a car's side does. Every other wipeout (walls, rails,
// ledges, static world, props, peds, plain bad landings) stays in Skate's own wipeout (hall of meat) and its own
// recovery (body settled / A or X / time limit, runtime log "bail ended ..."): skating, hold, camera and controls are
// untouched, nothing is stopped. bail_handoff_on=all restores the 0.9.0 behaviour (every wipeout), off never hands
// off. Each wipeout logs its verdict once.
namespace walk {
bool enabled();
void after_fall();
void board_rolls_on(const SvOutput& o, bool shoots = false);
bool board_stays();
bool ghost();
}  // namespace walk

float g_ride_wet = 0, g_wet_by = 1;  // how wet it is where she rolls (0 under a roof), ini wet_ground: wx::tick

namespace bail {
enum class Phase { idle, ragdoll, wait_world };
enum class Mode { off, vehicles, all };  // 2026-12-09 vehicle-ragdoll
struct Cfg {
    bool on = true;
    Mode mode = Mode::vehicles;  // 2026-12-09 vehicle-ragdoll: ini bail_handoff_on
    int veh_window_ms = 600, veh_defer_ms = 250;
    float veh_min_closing = 2.5f, veh_min_ns = 150.0f, veh_top_nz = 0.7f;
    bool veh_during = true;      // a qualifying car contact later in the same wipeout still hands off
    uint32_t type = react::kRagdollRelax;
    int ragdoll_ms = 2500;
    float vel_scale = 1.0f, max_speed = 20.0f, settle_speed = 0.5f, resample_m = 8.0f;
    int settle_ms = 700, min_ms = 800, max_ms = 12000, cooldown_ms = 3000;
    int getup_max_ms = 2500;   // 2026-12-09 lifecycle: get-up flag still up this long after the ragdoll = over
    float feet_tol = 0.6f;     // 2026-12-09 lifecycle: feet within this of the probed map ground = on the ground
    bool remount = true;
    bool health = true;  // ini gta_falls_health: a fall costs a little health (fall_core.hpp)
    bool cap = true;     // ini gta_falls_cap: the ground's own damage is held to the same cost in ordinary falls
    bool carry = true;   // ini gta_falls_carry: the ragdoll gets her speed from before the impact
    bool spin = true;    // ini gta_falls_spin
    bool uncalled = true;  // ini gta_falls_uncalled: also a fall when Skate lets her run it out, or something stops the board dead
    float hard_mps = 8;  // ini gta_falls_hard_mps: from this speed a fall is a crash and Leonida's damage stays
    fall::Cost cost;
};
bool b_run_out_falls = false;  // ini gta_falls_run_out: Leonida's ragdoll instead of Skate's run-out
struct St {
    Cfg cfg;
    std::atomic<bool> toggle{true};
    Phase phase = Phase::idle;
    vise::NativeHandle ped{};
    ULONGLONG t0 = 0, still_since = 0, next_log = 0, refused_until = 0;
    bool ragdolled = false, missing_logged = false, req_ret = false;
    vise::Vec3 vel{};
    int readback_in = 0;
    Guard wg;  // world-valid wait (respawn_world_valid reads spot / wait_gen)
    uint32_t count = 0, remounts = 0, aborts = 0;
    SvVec3 prev_v{};
    SvVec3 prev_p{NAN, NAN, NAN};
    ULONGLONG prev_t = 0;
    std::string last_wait;
    // 2026-12-09 lifecycle: ragdoll end time, raised spot (car roof / ledge: only the coarse pass is waited for)
    ULONGLONG rag_end = 0;
    bool raised = false;
    int hp = 0;  // health when the fall began; 0 = nothing (left) to take
    fall::Cap cap;
    float top_speed = 0;  // fastest of this fall, from just before it began
    fall::Recent recent;
    fall::Trail trail;
    fall::Before before;
    fall::Uncalled uncalled;  // ini gta_falls_uncalled, gta_falls_from_mps
    ULONGLONG run_out_till = 0;  // Skate's run-out animation plays until then
    ULONGLONG uncalled_ride = 0;
    vise::Vec3 spin{};
    float cost_mps = 0;     // what the fall costs goes by the speed left after the impact, as it did
    bool carried = false;
    float ep_top = 0;     // the same for the wipeout episode
    int bullets = 0;
    // 2026-12-09 vehicle-ragdoll: the current wipeout episode (first Wipeout tick .. first non-Wipeout tick)
    bool ep = false, ep_logged = false, ep_handed = false;
    ULONGLONG ep_t = 0, ep_ride = 0;  // first Wipeout tick; g->active_since of its ride
    SvVec3 ep_v{NAN, NAN, NAN};  // velocity chosen at the episode's first tick (speed drops during the wipeout)
    SvVec3 ep_p{};
    char ep_state[32] = {};
    uint32_t skate_bails = 0, veh_bails = 0;
    std::vector<dynamic::VehContact> scratch;
};
St& B() {
    static St s;
    return s;
}
bool active() { return B().phase != Phase::idle; }
bool runs_out(ULONGLONG now) { return now < B().run_out_till; }  // Skate's run-out plays
bool ragdolling() { return B().phase == Phase::ragdoll; }
bool on() { return B().cfg.on && B().cfg.mode != Mode::off && B().toggle.load(); }
const char* mode_name(Mode m) { return m == Mode::all ? "all" : m == Mode::vehicles ? "vehicles" : "off"; }  // 2026-12-09 vehicle-ragdoll
void VISE_CALL menu_toggle(void*, int32_t en) { B().toggle = en != 0; }

void init(const std::wstring& ini) {
    Cfg& c = B().cfg;
    c.on = ini_num(ini, "bail_handoff", 0) != 0;  // 2026-12-09: off by default (Skate's own bail everywhere: exact
                                                    // map / car / ped collision now; the user asked to drop the handoff)
    c.type = react::ragdoll_type(ini_str(ini, "bail_ragdoll_type", "relax"));
    c.ragdoll_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_ragdoll_ms", 2500)), 300, 20000);
    c.vel_scale = std::clamp(static_cast<float>(ini_num(ini, "bail_velocity_scale", 1.0)), 0.0f, 3.0f);
    c.max_speed = std::clamp(static_cast<float>(ini_num(ini, "bail_max_speed", 20)), 0.0f, 60.0f);
    c.settle_speed = std::clamp(static_cast<float>(ini_num(ini, "bail_settle_speed", 0.5)), 0.05f, 5.0f);
    c.settle_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_settle_ms", 700)), 0, 10000);
    c.min_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_min_ms", 800)), 0, 10000);
    c.max_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_max_ms", 12000)), 2000, 120000);
    c.cooldown_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_cooldown_ms", 3000)), 0, 60000);
    c.resample_m = std::clamp(static_cast<float>(ini_num(ini, "bail_resample_m", 8)), 0.0f, 200.0f);
    c.remount = ini_num(ini, "bail_remount", 1) != 0;
    c.getup_max_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_getup_max_ms", 2500)), 0, 20000);  // 2026-12-09 lifecycle
    c.feet_tol = std::clamp(static_cast<float>(ini_num(ini, "bail_feet_tolerance_m", 0.6)), 0.1f, 3.0f);
    {  // 2026-12-09 vehicle-ragdoll
        std::string m = ini_str(ini, "bail_handoff_on", "vehicles");
        for (char& ch : m) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        c.mode = m == "all" ? Mode::all : (m == "off" || m == "0" || m == "none") ? Mode::off : Mode::vehicles;
        if (m != "all" && m != "off" && m != "0" && m != "none" && m != "vehicles" && m != "vehicle")
            LOGW("bail: ini bail_handoff_on='%s' unknown (vehicles | all | off): using vehicles", m.c_str());
        if (ini_num(ini, "gta_falls", 1) != 0) {  // every fall Leonida's way; the two keys above are what the stock ini sets
            c.on = true;
            c.mode = Mode::all;
            c.getup_max_ms = std::max(c.getup_max_ms, 5000);  // the get-up takes about 3 s: let it finish
            LOGI("falls: GTA ragdoll and get-up for every fall (ini gta_falls=1, over bail_handoff and bail_handoff_on)");
        }
        c.health = ini_num(ini, "gta_falls_health", 1) != 0;
        c.cap = ini_num(ini, "gta_falls_cap", 1) != 0;
        c.carry = ini_num(ini, "gta_falls_carry", 1) != 0;
        c.spin = c.carry && ini_num(ini, "gta_falls_spin", 1) != 0;
        c.hard_mps = std::clamp(static_cast<float>(ini_num(ini, "gta_falls_hard_mps", 8)), 0.0f, 100.0f);
        c.uncalled = c.mode == Mode::all && ini_num(ini, "gta_falls_uncalled", 1) != 0;
        b_run_out_falls = ini_num(ini, "gta_falls_run_out", 0) != 0;
        B().uncalled = fall::Uncalled(std::clamp(static_cast<float>(ini_num(ini, "gta_falls_from_mps", 4.5)), 1.0f, 100.0f));
        if (c.uncalled)
            LOGI("falls: also when she would run a bail out on her feet or the board is stopped dead, from %.1f m/s (ini "
                 "gta_falls_uncalled, gta_falls_from_mps)", B().uncalled.from);
        if (c.cap)
            LOGI("falls: GTA's own damage held to 2-8 %% below %.1f m/s, never below half; faster is a crash and counts in "
                 "full, as do gunshots, people, cars and fire (ini gta_falls_cap, gta_falls_hard_mps)", c.hard_mps);
        else
            LOGI("falls: GTA's own damage left as it is (ini gta_falls_cap=0)");
        c.veh_window_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_vehicle_window_ms", 600)), 0, 5000);
        c.veh_defer_ms = std::clamp(static_cast<int>(ini_num(ini, "bail_vehicle_defer_ms", 250)), 0, 2000);
        c.veh_min_closing = std::clamp(static_cast<float>(ini_num(ini, "bail_vehicle_min_closing", 2.5)), 0.0f, 50.0f);
        c.veh_min_ns = std::clamp(static_cast<float>(ini_num(ini, "bail_vehicle_min_ns", 150)), 0.0f, 100000.0f);
        c.veh_top_nz = std::clamp(static_cast<float>(ini_num(ini, "bail_vehicle_top_nz", 0.7)), 0.0f, 1.01f);
        c.veh_during = ini_num(ini, "bail_vehicle_during_wipeout", 1) != 0;
        LOGI("bail handoff mode: %s (ini bail_handoff_on%s)%s; vehicle impact = a vehicle contact from %d ms before the "
             "wipeout to %s (+%d ms grace), normal |z| <= %.2f (not a roof / bonnet), closing speed >= %.1f m/s or |J| "
             ">= %.0f N s; world_dynamic %s",
             mode_name(c.mode), c.on ? "" : "; bail_handoff=0 overrides: OFF",
             c.mode == Mode::vehicles ? ": only wipeouts caused by a vehicle impact go to GTA ragdoll, every other "
                                        "wipeout stays in Skate (its own wipeout + recovery)"
             : c.mode == Mode::all    ? ": every wipeout goes to GTA ragdoll (0.9.0 behaviour)"
                                      : ": no wipeout goes to GTA ragdoll",
             c.veh_window_ms, c.veh_during ? "the end of the wipeout" : "the first wipeout tick", c.veh_defer_ms,
             c.veh_top_nz, c.veh_min_closing, c.veh_min_ns,
             dynamic::configured() ? "on" : "OFF (ini world_dynamic=0: no vehicle contacts, so no handoff in vehicles mode)");
    }
    LOGI("bail handoff config: %s; ragdoll %s %d ms, velocity x %.2f (max %.0f m/s); remount %s once the ragdoll has "
         "ended and the get-up is over (on foot, not ragdolled, not getting up; a get-up flag up > %d ms after the "
         "ragdoll counts as over; after >= %d ms; no speed condition), feet within %.2f m of the map ground = ground, "
         "higher = raised (car roof / ledge), max %d ms, resample when > %.0f m from the last sample, ignored %d ms "
         "after ACTIVE",
         c.on ? "ON" : "off (ini bail_handoff=0)", react::ragdoll_type_name(c.type), c.ragdoll_ms, c.vel_scale,
         c.max_speed, c.remount ? "on" : "OFF (ini bail_remount=0)", c.getup_max_ms, c.min_ms, c.feet_tol, c.max_ms,
         c.resample_m, c.cooldown_ms);
}

int health(const vise::NativeHandle& ped, bool full) {
    vise::NativeCall c;
    c.push_handle(ped);
    if (full) c.push_bool(false);
    const char* what = full ? "GET_ENTITY_MAX_HEALTH" : "GET_ENTITY_HEALTH";
    return nat(full ? 0x92E8F3C3EA28A89Full : 0x158C3F087DC97878ull, c, what) ? c.return_i32(0) : 0;
}
void set_health(const vise::NativeHandle& ped, int to) {
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_i32(to);
    c.push_handle(vise::NativeHandle{});
    c.push_bool(true);  // not while she is invincible
    c.push_bool(false);
    nat(0x742054EA53D89812ull, c, "SET_ENTITY_HEALTH");
}

// "I'm Bleeding" (hurt.luau) clears the game's damage marks after each hit it looks at, up to ten times a second. When it
// ran before us this tick, its event says that a person did it; a car is then only known by being there.
std::atomic<bool> person_hit{false};
void VISE_CALL on_hurt_hit(void*, vise_str_view_t, vise_str_view_t) { person_hit = true; }

int bullets(const vise::NativeHandle& ped) {
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_bool(false);
    c.push_bool(false);
    return nat(0x5B021AE768FCC610ull, c, "_GET_NUMBER_OF_BULLETS_IMPACTED_ENTITY") ? c.return_i32(0) : -1;
}
// What besides the ground may have taken health this tick; null = nothing.
const char* other_cause(const vise::NativeHandle& ped, bool person, bool shot) {
    if (shot) return "a bullet";
    if (person) return "a person";
    const auto mark = [&](uint64_t hash, const char* what) {
        vise::NativeCall c;
        c.push_handle(ped);
        return !nat(hash, c, what) || c.return_bool(0);  // no answer: not known, so left alone
    };
    if (mark(0xD2AD278166CB163Bull, "HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED")) return "a person";
    if (mark(0x219A3BDC96A283D9ull, "HAS_ENTITY_BEEN_DAMAGED_BY_ANY_VEHICLE")) return "a car";
    if (mark(0x2308366D5BBABA6Dull, "_IS_ENTITY_BEING_DAMAGED_BY_FIRE")) return "fire";
    if (dynamic::moving_vehicle_near(ped, 6.0f, 2.0f)) return "a moving car right there";
    return nullptr;
}
void cap_damage(const vise::NativeHandle& ped, float speed, ULONGLONG now) {
    St& b = B();
    // Her own throw is not a crash: right after it her speed says nothing new (b.top_speed has the ride's).
    if (std::isfinite(speed) && !(b.carried && now - b.t0 < 1500)) b.top_speed = std::max(b.top_speed, speed);
    const bool person = person_hit.exchange(false);
    if (!b.cfg.cap || b.cap.base <= 0) return;
    const int hits = bullets(ped);
    const bool shot = hits < 0 || hits > b.bullets;
    b.bullets = hits;
    const int hp = health(ped, false), full = health(ped, true), was = b.cap.seen, others = b.cap.others;
    const char* why = hp <= 0 || hp >= was ? nullptr
                      : b.top_speed >= b.cfg.hard_mps ? "a crash at speed" : other_cause(ped, person, shot);
    const int to = b.cap.step(b.cfg.cost, hp, full, b.top_speed, why != nullptr, now);
    if (to > 0) set_health(ped, to);
    if (to > 0)
        LOGI("bail #%u: the ground took %d (%d -> %d of %d) at up to %.1f m/s: set to %d", b.count, was - hp, was, hp,
             full, b.top_speed, to);
    else if (b.cap.others != others && was - hp > 1)
        LOGI("bail #%u: %d lost (%d -> %d of %d) at up to %.1f m/s, left as it is: %s", b.count, was - hp, was, hp, full,
             b.top_speed, why ? why : "taken back after a give-back");
}
void take_health(const vise::NativeHandle& ped) {
    St& b = B();
    const int before = std::exchange(b.hp, 0);
    if (!b.cfg.health || before <= 0) return;
    const int now = health(ped, false), full = health(ped, true);
    const float v = b.cost_mps;
    const int want = fall::health_after(b.cfg.cost, before, now, full, v);
    if (want > 0) set_health(ped, want);
    LOGI("bail #%u: health %d of %d before the fall at %.1f m/s, %d after it%s -> %d", b.count, before, full, v, now,
         want > 0 ? ", taking a little" : " (nothing more to take)", health(ped, false));
}

void end(const char* why, bool abort) {
    St& b = B();
    if (b.phase == Phase::idle) return;
    b.phase = Phase::idle;
    if (abort) {
        ++b.aborts;
        LOGW("bail #%u: handoff ended without a remount after %llu ms: %s (you are on foot; start again from the menu "
             "or LB + d-pad right)",
             b.count, GetTickCount64() - b.t0, why);
    } else {
        LOGI("bail #%u: handoff ended after %llu ms: %s", b.count, GetTickCount64() - b.t0, why);
    }
}

// Put back on the ground by the safety net: her throw is over, the ragdoll and getting up go on.
void landed_again() {
    St& b = B();
    b.vel = {}, b.spin = {}, b.still_since = 0;
}

void cancel(const char* why, bool abort = true) {  // 2026-12-09 lifecycle: abort=false for the user's own start
    if (active()) end(why, abort);
}

float len(const SvVec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// The first thing on the line from `a` to `b` (flags: 1 map, 2 cars, 16 objects).
bool line(const vise::NativeHandle& ped, const vise::Vec3& a, const vise::Vec3& b, int32_t flags, vise::Vec3* where, fall::Vel& normal) {
    vise::NativeCall c;
    c.push_vec3(a);
    c.push_vec3(b);
    c.push_i32(flags);
    c.push_handle(ped);
    c.push_i32(4);
    if (!nat(0x5CE1AA79C886F927ull, c, "START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE")) return false;
    const int32_t id = c.return_i32(0);
    if (!id) return false;
    Out16 hit{}, at{}, n{};
    alignas(16) uint64_t ent[2]{};
    vise::NativeCall r;
    r.push_i32(id);
    r.push_u64(reinterpret_cast<uint64_t>(&hit));
    r.push_u64(reinterpret_cast<uint64_t>(&at));
    r.push_u64(reinterpret_cast<uint64_t>(&n));
    r.push_u64(reinterpret_cast<uint64_t>(ent));
    r.push_bool(false);
    if (!nat(0xAEF704E212175383ull, r, "GET_SHAPE_TEST_RESULT") || r.return_i32(0) != 2) return false;
    int32_t h = 0;
    std::memcpy(&h, hit.v, 4);
    if (!h || !std::isfinite(n.v[0] + n.v[1] + n.v[2])) return false;
    normal = {n.v[0], n.v[1], n.v[2]};
    if (where) *where = {at.v[0], at.v[1], at.v[2]};
    return true;
}

// Skate's body may have gone into or through a wall when Leonida gets her, and behind a building's front there is no floor.
// `p` becomes the place in front of it, `normal` the wall's. False = nothing between where she was and where she is.
bool out_of_wall(const vise::NativeHandle& ped, const fall::Trail& trail, ULONGLONG now, SvVec3& p, fall::Vel& normal, const char*& how) {
    fall::Vel from{}, q{};
    int k = 0;
    while (trail.back(k, now, 500, q)) from = q, ++k;
    if (k < 2) return false;
    const auto floor_at = [](float x, float y, float z, float& gz) { return ground_probe(x, y, z + 0.6f, gz, nullptr); };
    float gz = NAN;
    for (const float up : {0.5f, 1.25f}) {
        vise::Vec3 at{};
        fall::Vel n{};
        if (!line(ped, {from.x, from.y, from.z + up}, {p.x, p.y, p.z + up}, 17, &at, n) || !std::isfinite(at.x + at.y)) continue;
        const float l = fall::flat(n);
        if (l < 0.5f) continue;  // a slope or a step, not a wall
        const float x = at.x + n.x / l * fall::kOffWall, y = at.y + n.y / l * fall::kOffWall;
        if (!floor_at(x, y, std::max(p.z, from.z), gz)) continue;
        p = {x, y, std::max(p.z, gz)};
        normal = n;
        return how = "a wall was between her and where she had been", true;
    }
    if (floor_at(p.x, p.y, p.z, gz)) return false;
    const float dx = from.x - p.x, dy = from.y - p.y, d = std::hypot(dx, dy);
    for (k = 1; trail.back(k, now, 1000, q); ++k) {
        if (!floor_at(q.x, q.y, q.z, gz)) continue;
        p = {q.x, q.y, std::max(q.z, gz)};
        normal = d > 0.01f ? fall::Vel{dx / d, dy / d, 0} : fall::Vel{};
        return how = "no floor at all under her there", true;
    }
    return false;
}

// What stands within `reach` m of her feet at `p`, the way (dx, dy) she was going: map, cars and objects, not people.
fall::Ahead ahead(const vise::NativeHandle& ped, const SvVec3& p, float dx, float dy, fall::Vel& normal, float reach = 1.3f) {
    const auto ray = [&](float up) {
        return line(ped, {p.x - dx * 0.3f, p.y - dy * 0.3f, p.z + up}, {p.x + dx * reach, p.y + dy * reach, p.z + up}, 19, nullptr, normal);
    };
    if (ray(1.25f)) return fall::Ahead::wall;
    return ray(0.7f) ? fall::Ahead::low : fall::Ahead::clear;
}
bool fin(const SvVec3& v) { return std::isfinite(v.x + v.y + v.z); }

// ---- 2026-12-09 vehicle-ragdoll: was this wipeout caused by a vehicle? --------------------------------------------
struct Verdict {
    bool impact = false;
    uint32_t n = 0, top = 0, slow = 0;  // vehicle contacts considered; of them on a roof / bonnet; too soft
    float best_closing = 0, best_ns = 0;
    dynamic::VehContact c{};  // the qualifying contact (impact) or the strongest one
    float c_closing = 0;
    bool c_top = false;
};

// |dot(v_skater - v_car, n)| with the larger of this tick's / the previous tick's skater velocity (the solve may
// already have matched the skater to the car on the contact tick). No usable normal: |v_skater - v_car|.
float closing_of(const dynamic::VehContact& c, float& nz_abs, bool& have_n) {
    const SvVec3 n = c.normal;
    const float nl = len(n);
    have_n = fin(n) && nl > 1e-3f;
    nz_abs = have_n ? std::fabs(n.z) / nl : 0.0f;
    float best = 0.0f;
    for (const SvVec3& sv : {c.sk_vel, c.sk_vel_prev}) {
        if (!fin(sv)) continue;
        const vise::Vec3 cv = c.car_vel;
        const SvVec3 rel{sv.x - cv.x, sv.y - cv.y, sv.z - cv.z};
        const float cl = have_n ? std::fabs(rel.x * n.x + rel.y * n.y + rel.z * n.z) / nl : len(rel);
        if (std::isfinite(cl)) best = std::max(best, cl);
    }
    return best;
}

Verdict vehicle_verdict(const std::vector<dynamic::VehContact>& cs, const Cfg& cfg) {
    Verdict v;
    float strongest = -1.0f;
    for (const dynamic::VehContact& c : cs) {
        ++v.n;
        float nz = 0;
        bool have_n = false;
        const float cl = closing_of(c, nz, have_n);
        const bool top = have_n && nz > cfg.veh_top_nz;
        const bool hard = cl >= cfg.veh_min_closing || (c.impulse && c.impulse_ns >= cfg.veh_min_ns);
        v.best_closing = std::max(v.best_closing, cl);
        if (c.impulse) v.best_ns = std::max(v.best_ns, c.impulse_ns);
        if (top) ++v.top;
        else if (!hard) ++v.slow;
        const float score = cl + c.impulse_ns / 75.0f;  // ~75 kg skater: N s -> m/s
        if (!v.impact && (top || !hard) && score > strongest) {
            strongest = score;
            v.c = c;
            v.c_closing = cl;
            v.c_top = top;
        }
        if (!top && hard && !v.impact) {  // the first (oldest) impact decides
            v.impact = true;
            v.c = c;
            v.c_closing = cl;
            v.c_top = false;
        }
    }
    return v;
}

// One line per Skate-kept wipeout (once per episode).
void log_skate_own(St& b, const char* why, const Verdict* vd, ULONGLONG now) {
    if (b.ep_logged) return;
    b.ep_logged = true;
    ++b.skate_bails;
    char veh[320] = "";
    if (vd) {
        float nd = 0, ns = 0;
        uint32_t nid = 0;
        const bool near_any = dynamic::nearest_vehicle(b.ep_p, nd, ns, nid);
        char nearest[96] = "no vehicle tracked";
        if (near_any) std::snprintf(nearest, sizeof(nearest), "nearest car #%u %.1f m (origin), %.1f m/s", nid, nd, ns);
        std::snprintf(veh, sizeof(veh),
                      "; %u vehicle contacts in the window (%u on a roof / bonnet, %u too soft: best closing %.1f m/s, "
                      "best |J| %.0f N s; need closing >= %.1f m/s or |J| >= %.0f N s with |n.z| <= %.2f); %s%s",
                      vd->n, vd->top, vd->slow, vd->best_closing, vd->best_ns, b.cfg.veh_min_closing, b.cfg.veh_min_ns,
                      b.cfg.veh_top_nz, nearest, dynamic::enabled() ? "" : "; world_dynamic is OFF (no car contacts)");
    }
    const bool later = vd && b.cfg.veh_during;  // a car impact later in this wipeout still hands off
    LOGI("bail (Skate's own) #%u: state '%s' at (%.2f, %.2f, %.2f), %llu ms in: no GTA handoff: %s%s -> Skate's wipeout "
         "and its own recovery (skating, camera and controls stay%s; ini bail_handoff_on=%s)",
         b.skate_bails, b.ep_state, b.ep_p.x, b.ep_p.y, b.ep_p.z, now - b.ep_t, why, veh,
         later ? "; a vehicle impact later in this wipeout still hands off" : "", mode_name(b.cfg.mode));
}

// ---- water: the game's own surface (sea, canals, pools; waves count), not wet ground or puddles ----
constexpr float kWaterM = 0.1f;  // this deep over the wheels
// GET_WATER_HEIGHT (v3, ptr f32 -> b) looks down from the point and is true where water stands above the ground there;
// TEST_VERTICAL_PROBE_AGAINST_ALL_WATER (v3, i32 flags, ptr f32 -> 0 nothing, 1 water, 2 ground) also knows water that has a shape
// of its own. Far under a surface with map between (a tunnel, a cellar) is not in the water.
bool in_water(const vise::NativeHandle& ped, float x, float y, float low, float& surface) {
    static const bool on = ini_num(g->ini_path, "water", 1) != 0;
    if (!on || !std::isfinite(x + y + low)) return false;
    const auto over = [&](float h) {
        if (!std::isfinite(h) || !(h > low + kWaterM) || h > low + 200) return false;
        fall::Vel n{};
        if (h > low + 0.5f && line(ped, {x, y, low + 0.2f}, {x, y, h}, 1, nullptr, n)) return false;
        return surface = h, true;
    };
    Out16 h{};
    vise::NativeCall a, b;
    a.push_vec3({x, y, low + 0.3f});
    a.push_u64(reinterpret_cast<uint64_t>(&h));
    if (nat(0xD77EC09603574DC0ull, a, "GET_WATER_HEIGHT") && a.return_bool(0) && over(h.v[0])) return true;
    h = {};
    b.push_vec3({x, y, low + 1.2f});
    b.push_i32(1);
    b.push_u64(reinterpret_cast<uint64_t>(&h));
    return nat(0xE1CEBD1DD4CBAE05ull, b, "TEST_VERTICAL_PROBE_AGAINST_ALL_WATER") && b.return_i32(0) == 1 && over(h.v[0]);
}

// She or the board touches water: the ride ends in this tick whatever Skate is doing, Leonida's ragdoll takes her in with her
// speed, and Leonida's swimming follows. The board goes on alone and can be pulled back as after any fall.
bool splash(const SvOutput& o, const vise::NativeHandle& ped, ULONGLONG now) {
    St& b = B();
    const SvVec3 p = o.skater_position, q = o.board_position;
    float surface = NAN;
    const bool her = in_water(ped, p.x, p.y, p.z, surface);
    if (!her && !(std::hypot(q.x - p.x, q.y - p.y) < 3.0f && in_water(ped, q.x, q.y, q.z, surface))) return false;
    SvVec3 v = fin(o.velocity) ? o.velocity : SvVec3{0, 0, 0};
    if (fin(b.prev_v) && now - b.prev_t < 250 && len(b.prev_v) > len(v)) v = b.prev_v;
    if (const float l = len(v); l > b.cfg.max_speed) v = {v.x * b.cfg.max_speed / l, v.y * b.cfg.max_speed / l, v.z * b.cfg.max_speed / l};
    const bool rolls = walk::board_stays() && b.cfg.remount;
    if (b.phase != Phase::idle) end("into the water", false);
    ++b.count;
    LOGI("bail #%u: %s in the water, surface %.2f, she at (%.2f, %.2f, %.2f), the board at %.2f, state '%s': GTA has her, (%.1f, %.1f, %.1f) m/s",
         b.count, her ? "she is" : "the board is", surface, p.x, p.y, p.z, q.z, o.state_utf8, v.x, v.y, v.z);
    stop_skating("in the water", false, rolls);
    if (rolls) walk::board_rolls_on(o);
    b.ped = ped;
    b.vel = {v.x, v.y, v.z};
    b.spin = {};
    b.carried = false;
    b.t0 = now;
    b.still_since = b.rag_end = 0;
    b.next_log = now + 1000;
    b.ragdolled = b.missing_logged = b.raised = false;
    b.last_wait.clear();
    b.hp = 0;  // water costs nothing
    b.ep = false;
    b.req_ret = false;
    react::request_ragdoll(ped, b.cfg.type, 1200, 1200, b.req_ret);
    react::set_velocity(ped, b.vel);
    b.readback_in = 2;
    b.phase = Phase::ragdoll;
    return true;
}

// In skate_tick while ACTIVE (after the stale check and the marker step, before the ped is placed). True = the
// handoff started (skating was stopped; the caller returns).
bool check(const SvOutput& o, const vise::NativeHandle& ped, ULONGLONG now, bool y) {
    St& b = B();
    const SvVec3 p = o.skater_position;
    SvVec3 dvel{NAN, NAN, NAN};
    if (std::isfinite(b.prev_p.x + b.prev_p.y + b.prev_p.z) && now > b.prev_t && now - b.prev_t < 250) {
        const float s = 1000.0f / static_cast<float>(now - b.prev_t);
        dvel = {(p.x - b.prev_p.x) * s, (p.y - b.prev_p.y) * s, (p.z - b.prev_p.z) * s};
    }
    const SvVec3 prev_v = b.prev_v;
    const float since = b.prev_t && now > b.prev_t ? static_cast<float>(now - b.prev_t) * 0.001f : 0;
    b.prev_v = o.velocity;
    b.recent.add(len(o.velocity), now);
    b.trail.add({p.x, p.y, p.z}, now);
    b.before.add({o.velocity.x, o.velocity.y, o.velocity.z}, now,
                 {o.skater_rotation.x, o.skater_rotation.y, o.skater_rotation.z, o.skater_rotation.w});
    b.prev_p = p;
    b.prev_t = now;
    const char* st = o.state_utf8;
    const bool by_skate = std::strncmp(st, "Wipeout", 7) == 0 || std::strstr(st, "Bail") != nullptr;
    auto why = fall::Uncalled::Why::none;
    if (b.uncalled_ride != g->active_since) b.uncalled_ride = g->active_since, b.uncalled.reset(), b.run_out_till = 0;
    if (b.cfg.uncalled && g->life_have) {
        const uint32_t ss = g->life.skate_state;
        fall::Uncalled::In in;
        in.v = {o.velocity.x, o.velocity.y, o.velocity.z};
        in.at = {p.x, p.y, p.z};
        in.t = now;
        in.on_foot = std::strncmp(st, "Biped", 5) == 0;  // the output is this step's, the lifecycle state may be the last one's
        const bool riding = !in.on_foot && !by_skate && g->life.phase == SV_LIFECYCLE_RIDING && g->life.board_possession == 0u;
        in.rolls = riding && ((ss >= 100 && ss <= 103) || (ss >= 200 && ss <= 202)) && !std::strstr(st, "Grind");
        in.on_board = in.rolls || (riding && ((ss >= 400 && ss <= 405) || ss == 104 || (ss >= 600 && ss <= 602)));
        in.loose = ss >= 500 && ss <= 501 && g->life.board_possession == 2u;
        in.asked = y;
        why = b.uncalled.tick(in);
        if (why == fall::Uncalled::Why::ran_out && !(b_run_out_falls && b.uncalled.before >= b.uncalled.from)) {
            // Skate's own run-out animation first, then Leonida's feet
            const uint64_t ms = fall::run_out_ms(b.uncalled.before);
            b.run_out_till = now + ms - carry::Dismount::kApartMs;  // that one waits too
            LOGI("walk: she runs a bail out at %.1f m/s: Skate's animation for %.1f s, then GTA has her (ini gta_falls_run_out)", b.uncalled.before, ms * 0.001);
            why = fall::Uncalled::Why::none;
        }
    }
    static weather::SlideOut slide_out{0, 1, static_cast<uint32_t>(GetTickCount64()) | 1u};
    const bool slides = g->life_have && g->life.skate_state == 101u && g->life.phase == SV_LIFECYCLE_RIDING && !by_skate;
    const float slid = slide_out.slid + since, held = slide_out.holds;
    if (!slides && slide_out.slid > .2f && g_ride_wet > 0)
        LOGI("powerslide of %.1f s on a road %.0f%% wet: it held (the chance that it gives out was %.0f%%)", slide_out.slid, g_ride_wet * 100.0f, (1 - held) * 100.0f);
    const bool shot_out = slide_out.tick(slides, g_ride_wet, std::hypot(o.velocity.x, o.velocity.y), g_wet_by, since) &&
                          why == fall::Uncalled::Why::none;
    const bool wipe = by_skate || why != fall::Uncalled::Why::none || shot_out;
    // ---- 2026-12-09 vehicle-ragdoll: wipeout episodes (first Wipeout tick .. first other state, per ride) ----
    if (b.ep && b.ep_ride != g->active_since) b.ep = false;  // a new ride: the old episode is gone (no log)
    if (!wipe) {
        if (b.ep && !b.ep_handed && b.ep_logged)
            LOGI("bail (Skate's own) #%u: wipeout over after %llu ms, state '%s' (Skate's recovery; still skating)",
                 b.skate_bails, now - b.ep_t, st);
        b.ep = false;
        return false;
    }
    if (!b.ep) {
        b.ep = true;
        b.ep_logged = b.ep_handed = false;
        b.ep_t = now;
        b.ep_ride = g->active_since;
        b.ep_p = p;
        std::snprintf(b.ep_state, sizeof(b.ep_state), "%s", st);
        SvVec3 v0 = o.velocity;  // as the handoff below: the larger of this / the previous tick, else the position delta
        if (!fin(v0) || (fin(prev_v) && len(prev_v) > len(v0))) v0 = prev_v;
        if (!fin(v0)) v0 = fin(dvel) ? dvel : SvVec3{0, 0, 0};
        b.ep_v = v0;
        b.ep_top = b.recent.top(now);
    }
    if (b.ep_handed || b.phase != Phase::idle) return false;
    if (react::hulk_on()) {  // 2026-12-09 nativebump: Hulk never hands a bail to GTA
        log_skate_own(b, "Hulk on (pad card Debug > Hulk)", nullptr, now);
        return false;
    }
    if (!on()) {
        log_skate_own(b, b.cfg.mode == Mode::off || !b.cfg.on ? "handoff off (ini)" : "handoff off (menu toggle)",
                      nullptr, now);
        return false;
    }
    if (now < b.refused_until) return false;
    // 2026-12-09 lifecycle: Skate's own off-board states (BipedGround / BipedAir / OffBoardPushing / LandingOnDeck,
    // Teleporting, possession held, phase MOUNTING / DISMOUNTING / RELEASED) are walking with the board, not a bail.
    if (life_off_board() && why != fall::Uncalled::Why::ran_out) return false;
    if (now - g->active_since < static_cast<ULONGLONG>(b.cfg.cooldown_ms)) {
        if (now - b.ep_t >= static_cast<ULONGLONG>(b.cfg.veh_defer_ms))
            log_skate_own(b, "within bail_cooldown_ms of the start", nullptr, now);
        return false;
    }
    if (!std::isfinite(p.x + p.y + p.z)) return false;
    Verdict vd;
    if (b.cfg.mode == Mode::vehicles) {
        const ULONGLONG win = static_cast<ULONGLONG>(b.cfg.veh_window_ms);
        ULONGLONG since = b.ep_t > win ? b.ep_t - win : 0;
        since = std::max<ULONGLONG>(since, g->active_since);  // never a contact from an earlier ride
        dynamic::vehicle_contacts(since, b.scratch);
        if (!b.cfg.veh_during) {  // only contacts up to the decision point (first tick + grace)
            const ULONGLONG until = b.ep_t + static_cast<ULONGLONG>(b.cfg.veh_defer_ms);
            std::erase_if(b.scratch, [&](const dynamic::VehContact& c) { return c.t > until; });
        }
        vd = vehicle_verdict(b.scratch, b.cfg);
        if (!vd.impact) {
            // Wait bail_vehicle_defer_ms for the contacts of the wipeout tick (world_dynamic reads them after this
            // check, one tick later); then log the verdict once. With bail_vehicle_during_wipeout=1 a car that hits
            // the wiping-out skater later still hands off (the next ticks keep checking).
            if (now - b.ep_t >= static_cast<ULONGLONG>(b.cfg.veh_defer_ms))
                log_skate_own(b, "no vehicle impact", &vd, now);
            return false;
        }
    }
    // Under the GTA ground (the Skate world had a hole): GTA physics would drop the ped into the void. Leave it to the
    // fall guard.
    float under = NAN, above = NAN;
    const bool floor_near = ground_probe(p.x, p.y, p.z + 0.5f, under, nullptr) && under > p.z - 3.0f;
    if (g->guard.falling ||
        (!floor_near && ground_probe(p.x, p.y, p.z + 3.0f, above, nullptr) && above > p.z + 0.5f)) {
        b.refused_until = now + 1000;
        LOGW("bail: state '%s' at (%.2f, %.2f, %.2f) but the skater is under the GTA ground (ground above %.2f, fall "
             "guard falling %d): no handoff (the fall guard handles it)",
             st, p.x, p.y, p.z, above, g->guard.falling ? 1 : 0);
        return false;
    }
    // Velocity: the output's (GTA world m/s), or the previous tick's when larger (speed drops on the wipeout tick),
    // or the position delta when neither is finite.
    SvVec3 v = o.velocity;
    if (!std::isfinite(v.x + v.y + v.z) || (std::isfinite(prev_v.x + prev_v.y + prev_v.z) && len(prev_v) > len(v)))
        v = prev_v;
    if (!std::isfinite(v.x + v.y + v.z)) v = std::isfinite(dvel.x + dvel.y + dvel.z) ? dvel : SvVec3{0, 0, 0};
    // 2026-12-09 vehicle-ragdoll: decided a few ticks into the wipeout: the first tick's velocity when it was larger
    // (Skate's speed drops during the wipeout), within the grace time only (a late car hit uses the current push).
    if (now - b.ep_t <= static_cast<ULONGLONG>(b.cfg.veh_defer_ms) + 100 && fin(b.ep_v) && len(b.ep_v) > len(v))
        v = b.ep_v;
    const SvVec3 left = v;
    fall::Throw th;
    fall::Ahead front = fall::Ahead::clear;
    SvVec3 clear_at = p;
    fall::Vel behind{};
    const char* moved = nullptr;
    const bool in_wall = out_of_wall(ped, b.trail, now, clear_at, behind, moved);
    fall::Vel was{}, turn{};
    if (b.cfg.carry && b.before.get(now, why == fall::Uncalled::Why::ran_out ? std::max<ULONGLONG>(g->active_since, now - 300) : g->active_since, was, &turn)) {
        fall::Vel wall{};
        const float s = fall::flat(was);
        if (in_wall) front = fall::Ahead::wall, wall = behind;
        else if (s > fall::flat({v.x, v.y, v.z}) + fall::kLost) front = ahead(ped, p, was.x / s, was.y / s, wall);
        th = fall::thrown({v.x, v.y, v.z}, was, turn, front, wall);
        v = {th.vel.x, th.vel.y, th.vel.z};
    }
    if (const float l = fall::flat(behind); in_wall && l > 0.01f) {  // never back into it
        const float into = (v.x * behind.x + v.y * behind.y) / l;
        if (into < -3.0f) v.x -= (into + 3.0f) * behind.x / l, v.y -= (into + 3.0f) * behind.y / l;
    }
    if (shot_out) {  // the board shoots on from under her: her feet go with it, the rest of her stays behind
        const float s = std::max(0.1f, fall::flat({v.x, v.y, v.z}));
        th.spin = {v.y / s * weather::SlideOut::kBack, -v.x / s * weather::SlideOut::kBack, 0};
        v.x *= weather::SlideOut::kKeeps, v.y *= weather::SlideOut::kKeeps;
    }
    float k = b.cfg.vel_scale;
    if (len(v) * k > b.cfg.max_speed && len(v) > 0) k = b.cfg.max_speed / len(v);
    const vise::Vec3 hv{v.x * k, v.y * k, v.z * k};
    ++b.count;
    b.ep_handed = true;  // 2026-12-09 vehicle-ragdoll
    if (b.cfg.mode == Mode::vehicles) {
        ++b.veh_bails;
        const dynamic::VehContact& c = vd.c;
        const float cs = std::sqrt(c.car_vel.x * c.car_vel.x + c.car_vel.y * c.car_vel.y + c.car_vel.z * c.car_vel.z);
        const long long dt_ms = static_cast<long long>(c.t) - static_cast<long long>(b.ep_t);
        LOGI("bail #%u: VEHICLE impact -> GTA ragdoll handoff: car #%u model %016llX, %s record %lld ms %s the first "
             "Wipeout tick at (%.2f, %.2f, %.2f), normal (%.2f, %.2f, %.2f), closing %.1f m/s, |J| %.0f N s, car speed "
             "%.1f m/s (%u vehicle contacts in the window, %u on a roof / bonnet, %u too soft; ini bail_handoff_on=vehicles)",
             b.count, c.id, static_cast<unsigned long long>(c.model), c.impulse ? "impulse" : "hit", dt_ms < 0 ? -dt_ms : dt_ms,
             dt_ms < 0 ? "before" : "after", c.point.x, c.point.y, c.point.z, c.normal.x, c.normal.y, c.normal.z,
             vd.c_closing, c.impulse_ns, cs, vd.n, vd.top, vd.slow);
    } else if (shot_out) {
        LOGI("bail #%u: the grip gave out %.1f s into a powerslide at %.1f m/s, road %.0f%% wet: the board shoots on, she falls backwards", b.count, slid,
             std::hypot(o.velocity.x, o.velocity.y), g_ride_wet * 100.0f);
    } else if (why == fall::Uncalled::Why::none) {
        LOGI("bail #%u: every wipeout is handed to GTA (ini bail_handoff_on=all)", b.count);
    } else {
        LOGI("bail #%u: %s at %.1f m/s, Skate calls no wipeout: a fall all the same (ini gta_falls_uncalled)", b.count,
             why == fall::Uncalled::Why::ran_out ? "she came off the board and would run it out" : "the board was stopped dead",
             b.uncalled.before);
    }
    LOGI("bail #%u: state '%s' at (%.2f, %.2f, %.2f): skater velocity output (%.2f, %.2f, %.2f) |%.2f|, previous tick "
         "|%.2f|, position delta (%.2f, %.2f, %.2f) |%.2f| -> handoff velocity (%.2f, %.2f, %.2f) |%.2f| m/s; GTA floor "
         "%s",
         b.count, st, p.x, p.y, p.z, o.velocity.x, o.velocity.y, o.velocity.z, len(o.velocity), len(prev_v), dvel.x,
         dvel.y, dvel.z, len(dvel), hv.x, hv.y, hv.z, std::sqrt(hv.x * hv.x + hv.y * hv.y + hv.z * hv.z),
         floor_near ? "within 3 m below" : "not within 3 m (in the air)");
    LOGI("bail #%u: before the impact (%.2f, %.2f, %.2f), after it (%.2f, %.2f, %.2f), %s: %s, spin (%.1f, %.1f, %.1f) rad/s",
         b.count, was.x, was.y, was.z, left.x, left.y, left.z,
         front == fall::Ahead::wall ? "a wall ahead" : front == fall::Ahead::low ? "something hip-high ahead" : "nothing tall ahead",
         th.carried ? "her speed carries on" : "no speed lost at once, left as it is", th.spin.x, th.spin.y, th.spin.z);
    const bool rolls = walk::board_stays() && b.cfg.remount;
    stop_skating("bail handoff", false, rolls);  // sv_deactivate, hold released, camera off, board left, pose stops
    if (in_wall) {
        place_ped(ped, {clear_at.x, clear_at.y, clear_at.z + g->cfg.ped_z_offset});
        LOGI("bail #%u: her body was at (%.2f, %.2f, %.2f) but %s: GTA gets her at (%.2f, %.2f, %.2f), wall normal (%.2f, %.2f)", b.count,
             p.x, p.y, p.z, moved, clear_at.x, clear_at.y, clear_at.z, behind.x, behind.y);
    }
    if (rolls) walk::board_rolls_on(o, shot_out);
    b.ped = ped;
    b.vel = hv;
    b.spin = b.cfg.spin ? vise::Vec3{th.spin.x, th.spin.y, th.spin.z} : vise::Vec3{};
    b.carried = th.carried;
    b.cost_mps = std::min(len(left) * b.cfg.vel_scale, b.cfg.max_speed);
    b.t0 = now;
    b.still_since = 0;
    b.next_log = now + 1000;
    b.ragdolled = false;
    b.missing_logged = false;
    b.last_wait.clear();
    b.rag_end = 0;     // 2026-12-09 lifecycle
    b.raised = false;
    b.hp = health(ped, false);
    b.cap.start(b.hp, health(ped, true));
    b.top_speed = std::max(b.ep_top, b.cost_mps);
    b.bullets = bullets(ped);
    person_hit = false;
    bool ret = false;
    const bool called = react::request_ragdoll(ped, b.cfg.type, b.cfg.ragdoll_ms, b.cfg.ragdoll_ms, ret);
    b.req_ret = ret;
    const bool vs = react::set_velocity(ped, hv);
    b.readback_in = 2;
    b.phase = Phase::ragdoll;
    LOGI("bail #%u: GTA takes over: _REQUEST_RAGDOLL_FOR_PED(player, %s, %d ms) -> %s; SET_ENTITY_VELOCITY(%.2f, %.2f, "
         "%.2f) %s; frozen=%d collisionDisabled=%d",
         b.count, react::ragdoll_type_name(b.cfg.type), b.cfg.ragdoll_ms, called ? (ret ? "1" : "0") : "CALL FAILED",
         hv.x, hv.y, hv.z, vs ? "called" : "FAILED", frozen(ped) ? 1 : 0, coll_disabled(ped) ? 1 : 0);
    return true;
}

void begin_remount(const vise::Vec3& pos, float gz, ULONGLONG now, const char* why) {
    St& b = B();
    if (!b.cfg.remount) return end("settled; remount off (ini bail_remount=0)", false);
    Runtime& r = g->run;
    if (!r.live()) return end("settled, but the runtime is not live", true);
    SvOutput o{};
    if (rt_output(o) && o.status == SV_STATUS_ERROR) recover_runtime("bail remount");
    const vise::Vec3 spot{pos.x, pos.y, gz};
    const Sampler& s = g->smp;
    const float from_sample = s.have ? std::hypot(spot.x - s.last_cx, spot.y - s.last_cy) : 1e9f;
    // A sample already running around this spot (started while she lay there) is the one to wait for.
    const bool running = s.st == SampleState::probing;
    if (running ? std::hypot(spot.x - s.cx, spot.y - s.cy) > b.cfg.resample_m : from_sample > b.cfg.resample_m)
        sample_begin("bail remount", &spot, gz + g->cfg.follow_up);
    fine::force_pass(spot.x, spot.y, spot.z);
    Guard& w = b.wg;
    w.spot = spot;
    w.wait_t0 = now;
    w.next_check = now + 50;
    w.wait_gen = g->smp.generation;
    w.pushes_seen = g->push_count;
    w.next_push = now + 1500;
    b.last_wait.clear();
    b.phase = Phase::wait_world;
    LOGI("bail #%u: %s after %llu ms at (%.2f, %.2f), ground %.2f (%.1f m from the last coarse sample%s): remount once the "
         "world under the spot is valid (at most %.0f s)",
         b.count, why, now - b.t0, spot.x, spot.y, gz, from_sample,
         running ? ": sampling already" : from_sample > b.cfg.resample_m ? ": resampling" : "", g->cfg.restart_wait_s);
}

// Every tick (tick_body, after skate_tick).
void tick() {
    St& b = B();
    if (b.phase == Phase::idle) return;
    const ULONGLONG now = GetTickCount64();
    const vise::NativeHandle ped = player_ped();
    if (!same(ped, b.ped)) return end("the player ped changed (character swap?)", true);
    if (!exists(ped)) return end("the player ped no longer exists", true);
    {
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_bool(true);
        if (ent_bool(nh::IS_ENTITY_DEAD, ped, "IS_ENTITY_DEAD") ||
            (nat(nh::IS_PED_DEAD_OR_DYING, c, "IS_PED_DEAD_OR_DYING") && c.return_bool(0)))
            return end("the player died", true);
    }
    {
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_bool(false);
        c.push_bool(false);
        c.push_bool(true);
        if (nat(nh::IS_PED_IN_ANY_VEHICLE, c, "IS_PED_IN_ANY_VEHICLE") && c.return_bool(0))
            return end("the player entered a vehicle", true);
    }
    if (g->skate != SkateState::off) return end("skating again (started elsewhere)", false);
    if (b.readback_in > 0 && --b.readback_in == 0) {
        const vise::Vec3 v = react::velocity(ped);
        LOGI("bail #%u: readback %llu ms: velocity (%.2f, %.2f, %.2f) (asked (%.2f, %.2f, %.2f)), ragdoll %d", b.count,
             now - b.t0, v.x, v.y, v.z, b.vel.x, b.vel.y, b.vel.z, react::is_ragdoll(ped) ? 1 : 0);
    }
    if (b.phase == Phase::ragdoll) {
        const bool rag = react::is_ragdoll(ped);
        if (rag && !b.ragdolled) {
            b.ragdolled = true;
            const bool early = now - b.t0 < 1500;  // the momentum only makes sense right after the bail
            // The spin first: whatever it does to her speed, the speed is set after it.
            const bool sp_ = early && (b.spin.x != 0 || b.spin.y != 0 || b.spin.z != 0) && react::set_spin(ped, b.spin);
            const bool vs = early && react::set_velocity(ped, b.vel);
            if (vs) b.readback_in = 2;
            LOGI("bail #%u: ragdoll active after %llu ms%s%s", b.count, now - b.t0, sp_ ? ", spin set" : "",
                 vs ? ": SET_ENTITY_VELOCITY again on the ragdoll" : (early ? ": SET_ENTITY_VELOCITY FAILED" : ""));
        }
        if (!rag && !b.ragdolled && !b.missing_logged && now - b.t0 > 1000) {
            b.missing_logged = true;
            LOGW("bail #%u: no ragdoll 1 s after the request (returned %d): settling on GTA's own physics", b.count,
                 b.req_ret ? 1 : 0);
        }
        const float sp = react::speed(ped);
        if (std::isfinite(sp) && sp < b.cfg.settle_speed) {
            if (!b.still_since) b.still_since = now;
        } else {
            b.still_since = 0;
        }
        const bool up = react::getting_up(ped);
        const bool on_foot = ent_bool(nh::IS_PED_ON_FOOT, ped, "IS_PED_ON_FOOT");
        const vise::Vec3 pos = coords(ped);
        float gz = NAN;
        const bool gok = std::isfinite(pos.x + pos.y + pos.z) && ground_probe(pos.x, pos.y, pos.z + 0.5f, gz, nullptr);
        const float hag = gok ? pos.z - gz : NAN;
        const bool near_ground = gok && hag > -0.5f && hag < g->cfg.ped_z_offset + 0.6f;
        const ULONGLONG el = now - b.t0;
        // 2026-12-09 lifecycle: settled = ragdoll over + get-up over + on foot (no speed condition; see the namespace
        // comment). A ragdoll that never started counts as over once the request is 1 s old.
        if (rag) b.rag_end = 0;
        else if (!b.rag_end && (b.ragdolled || el > 1000)) b.rag_end = now;
        // She lies still: sample the world around her now (about 2 s), so it is ready when the get-up ends.
        if (b.still_since && now - b.still_since >= 250 && gok && b.cfg.remount) {
            const Sampler& s = g->smp;
            const bool running = s.st == SampleState::probing;
            const float off = running ? std::hypot(pos.x - s.cx, pos.y - s.cy)
                              : s.have ? std::hypot(pos.x - s.last_cx, pos.y - s.last_cy) : 1e9f;
            if (off > b.cfg.resample_m * 0.5f) {  // half: room for a few steps after the get-up
                const vise::Vec3 spot{pos.x, pos.y, gz};
                sample_begin("bail, lying still", &spot, gz + g->cfg.follow_up);
            }
        }
        if (b.hp) cap_damage(ped, sp, now);
        if (b.hp && b.rag_end) take_health(ped);
        const ULONGLONG since_rag = b.rag_end ? now - b.rag_end : 0;
        const bool up_stuck = up && b.rag_end && since_rag > static_cast<ULONGLONG>(b.cfg.getup_max_ms);
        const bool settled =
            el >= static_cast<ULONGLONG>(b.cfg.min_ms) && !rag && b.rag_end &&
            (((!up || up_stuck) && on_foot) || ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING"));
        (void)near_ground;  // logged only: the spot choice below uses the feet height
        if (now >= b.next_log) {
            b.next_log = now + 1000;
            LOGI("bail #%u: %llu ms: speed %.2f m/s (still %llu ms), ragdoll %d (seen %d, over for %llu ms), getting up %d, "
                 "on foot %d, ped at (%.2f, %.2f, %.2f) %.2f m above the ground",
                 b.count, el, sp, b.still_since ? now - b.still_since : 0ull, rag ? 1 : 0, b.ragdolled ? 1 : 0, since_rag,
                 up ? 1 : 0, on_foot ? 1 : 0, pos.x, pos.y, pos.z, hag);
        }
        if (settled && walk::enabled() && b.cfg.remount) {
            end(up_stuck ? "GTA's get-up counted as over" : "on her feet again: GTA's own walking", false);
            return walk::after_fall();
        }
        if (settled) {
            if (up_stuck)
                LOGI("bail #%u: IS_PED_GETTING_UP still 1 %llu ms after the ragdoll (> bail_getup_max_ms %d): counted as "
                     "over",
                     b.count, since_rag, b.cfg.getup_max_ms);
            const float feet = pos.z - g->cfg.ped_z_offset;
            if (gok && std::fabs(feet - gz) <= b.cfg.feet_tol) {
                b.raised = false;
                return begin_remount(pos, gz, now, "ragdoll and get-up over");
            }
            // car roof / ledge (or no map ground found): start where the feet are
            b.raised = true;
            LOGI("bail #%u: ragdoll and get-up over with the feet %.2f m %s the map ground (%s): remounting on the spot "
                 "the ped stands on",
                 b.count, gok ? std::fabs(feet - gz) : 0.0f, gok && feet > gz ? "above" : "off",
                 gok ? "car roof / ledge?" : "no map ground under the ped");
            return begin_remount(pos, feet, now, "ragdoll and get-up over (raised spot)");
        }
        if (el > static_cast<ULONGLONG>(b.cfg.max_ms))
            return end("bail_max_ms reached while the ped was still ragdolled / getting up / not on foot", true);
        return;
    }
    // Phase::wait_world
    if (now < b.wg.next_check) return;
    b.wg.next_check = now + 50;
    {  // 2026-12-09 lifecycle: the player walked away from the spot: remount where they are now (resampled there)
        const vise::Vec3 pos = coords(ped);
        if (std::isfinite(pos.x + pos.y) && std::hypot(pos.x - b.wg.spot.x, pos.y - b.wg.spot.y) > 3.0f) {
            float gz = NAN;
            const bool gok = ground_probe(pos.x, pos.y, pos.z + 0.5f, gz, nullptr);
            const float feet = pos.z - g->cfg.ped_z_offset;
            LOGI("bail #%u: the ped moved %.1f m from the remount spot while the world was checked: new spot",
                 b.count, std::hypot(pos.x - b.wg.spot.x, pos.y - b.wg.spot.y));
            b.raised = !(gok && std::fabs(feet - gz) <= b.cfg.feet_tol);
            return begin_remount(pos, b.raised ? feet : gz, now, "moved: new spot");
        }
    }
    std::string miss;
    float cz = NAN, fz = NAN, rz = NAN;
    // 2026-12-09 lifecycle: a raised spot (car roof / ledge) is not the map ground the checks compare with: wait only
    // for the resample (coarse pass of this generation, fine pass) there.
    bool valid = false;
    if (b.raised) {
        const Sampler& s = g->smp;
        if (s.st == SampleState::probing || s.generation < b.wg.wait_gen || !s.have) miss = "coarse sample running";
        else if (fine::enabled() && fine::busy()) miss = "fine pass running";
        else if (!g->run.live()) miss = "runtime not live";
        else valid = true;
        if (valid) g_start_z_override = b.wg.spot.z;
    } else {
        valid = respawn_world_valid(b.wg, miss, cz, fz, rz);
    }
    if (valid) {
        LOGI("bail #%u: world valid under (%.2f, %.2f) after %llu ms (coarse z %.2f, fine z %.2f, runtime z %.2f): "
             "remounting (start_skating)%s",
             b.count, b.wg.spot.x, b.wg.spot.y, now - b.wg.wait_t0, cz, fz, rz,
             b.raised ? " on the raised spot (resample done; z checks skipped)" : "");
        b.phase = Phase::idle;
        start_skating("bail remount");  // 2026-12-09 lifecycle: standing, board in hand
        if (g->skate != SkateState::off || g->run.start_pending_until) {
            ++b.remounts;
            LOGI("bail #%u: remounted (%s; %u remounts, %u aborted)", b.count,
                 g->skate != SkateState::off ? "activating" : "start pending: runtime loading", b.remounts, b.aborts);
        } else {
            ++b.aborts;
            LOGW("bail #%u: remount start refused (see the start line above): you are on foot", b.count);
        }
        return;
    }
    if (now - b.wg.wait_t0 > static_cast<ULONGLONG>(g->cfg.restart_wait_s * 1000.0f))
        return end(("the world under the spot is still not valid: " + miss).c_str(), true);
    if (miss != b.last_wait) {
        b.last_wait = miss;
        LOGI("bail #%u: remount waits: %s", b.count, miss.c_str());
    }
    if (miss.rfind("runtime", 0) == 0) {  // as the fall guard: push the current world if nothing was pushed for 1.5 s
        if (g->push_count != b.wg.pushes_seen) {
            b.wg.pushes_seen = g->push_count;
            b.wg.next_push = now + 1500;
        } else if (now >= b.wg.next_push) {
            b.wg.next_push = now + 1500;
            push_host_world("bail remount check");
            b.wg.pushes_seen = g->push_count;
        }
    }
}
}  // namespace bail
// ---- end 2026-12-09 bail handoff ----

namespace rideprefs {
std::atomic<unsigned> difficulty{0}, style{0};  // Easy = the runtime's default (owner 2026-12-14: PR #3 had Normal)
std::atomic<bool> diff_user{false};  // sv_set_difficulty is sent only after the user (or the ini) picked a level; quickmenu's motor boost owns it otherwise
int icons=0;
std::atomic<int> ground{2};  // how much grass, dirt and gravel slow the board
const char* grounds[]{"Grass and dirt: no effect","Grass and dirt: Light","Grass and dirt: Normal","Grass and dirt: Strong"};
void VISE_CALL ground_next(void*) { ground=(ground.load()+1)%4; }
std::atomic<bool> dirty{true};
const char* levels[]{"Difficulty: Easy","Difficulty: Normal","Difficulty: Hardcore"};
const char* styles[]{"Style: Default","Style: Loose","Style: Gonzo","Style: Aggressive"};
void VISE_CALL replay(void*) { if(g && g->skate==SkateState::active) rideclip::request=true; }
void VISE_CALL air_toggle(void*, int32_t on){ unlimited=on!=0; dirty=true; }
void VISE_CALL level(void*) { difficulty=(difficulty.load()+1)%3; diff_user=true; dirty=true; }
void VISE_CALL change(void*) { style=(style.load()+1)%4; dirty=true; }
void load(const wchar_t* file) {
    for(int i=0;i<2;++i)
        ride_rates::values[i]=std::clamp(int(GetPrivateProfileIntW(L"Ride",i?L"FlipTenths":L"GravityTenths",10,file)),ride_rates::low[i],ride_rates::high[i]);
    ride_rates::grind=std::clamp(int(GetPrivateProfileIntW(L"Ride",L"GrindAssistLevel",2,file)),0,4);
    ground=std::clamp(int(GetPrivateProfileIntW(L"Ride",L"GroundSlow",2,file)),0,3);
    icons=GetPrivateProfileIntW(L"Ride",L"ReplayIcons",0,file)%3;
    rideclip::smoothing=GetPrivateProfileIntW(L"Ride",L"SmoothMotion",1,file)!=0;
    unlimited=GetPrivateProfileIntW(L"Ride",L"UnlimitedAir",1,file)!=0;
    difficulty=GetPrivateProfileIntW(L"Ride",L"Difficulty",0,file)%3;
    diff_user=difficulty.load()!=0;
    style=GetPrivateProfileIntW(L"Ride",L"Style",0,file)%4;
}
void apply(Runtime& r,bool activating) {
    if(ride_rates::changed || activating){
        using SetRates=unsigned(__cdecl*)(unsigned,unsigned);
        auto set=reinterpret_cast<SetRates>(GetProcAddress(r.mod,"sv_set_ride_tuning"));
        auto* v=ride_rates::values;
        unsigned ok=0;
        auto tune=[&]{ if(set) ok=set(v[0],v[1]); };
        if(!guarded(tune) || !ok) LOGW("Ride tuning unavailable in runtime");
        else {
            LOGI("Physics: gravity %.1fx, flip speed %.1fx",v[0]*.1,v[1]*.1);

        }
        using SetGrind=unsigned(__cdecl*)(unsigned);
        auto grind=reinterpret_cast<SetGrind>(GetProcAddress(r.mod,"sv_set_grind_assist"));
        unsigned accepted=0;
        auto applyGrind=[&]{if(grind)accepted=grind(ride_rates::grind);};
        if(!guarded(applyGrind) || !accepted)LOGW("Grind Assist unavailable in runtime");
        else LOGI("Grind Assist: %s",ride_rates::levels[ride_rates::grind]);
        ride_rates::changed=false;
    }
    bool save=dirty.exchange(false);
    if (!save && !activating) return;
    auto d=difficulty.load(), s=style.load();
    auto level_fn=reinterpret_cast<SvSetDifficultyFn>(GetProcAddress(r.mod,"sv_set_difficulty"));
    auto style_fn=reinterpret_cast<SvSetRidingStyleFn>(GetProcAddress(r.mod,"sv_set_riding_style"));
    auto limit_fn=reinterpret_cast<SvSetAirLimitFn>(GetProcAddress(r.mod,"sv_set_air_limit"));
    const bool unbounded=airtime();
    unsigned queued=0;
    unsigned a=0,b=0;
    auto call=[&]{if(limit_fn) queued=limit_fn(r.rt,unbounded ? 0.f : 30.f); if(level_fn && diff_user) a=level_fn(r.rt,d); if(style_fn) b=style_fn(r.rt,s);};
    if (!guarded(call)) { LOGW("Ride settings call failed"); return; }
    LOGI("Unlimited airtime %s (queued %u)",unbounded ? "on" : "off",queued);
    LOGI("Ride %s (%u%s), %s (%u)",levels[d],a,diff_user?"":", not sent: runtime default",styles[s],b);

}
}
std::wstring skate_dir();

// Lucia's and Jason's own skater setup (skater_setup.hpp). Stance, style and board are the mod's existing settings;
// posture, trucks and wheels are only here.
namespace skaters {
skater::Book book;
int posture = 0, trucks = 7, wheels = 7;
bool send = true;
std::wstring file;
constexpr const char* postures[] = {"Default", "Stiff", "Slouch", "Buff"};

skater::Setup live() {
    return {camera::g_goofy.load() ? 1 : 0, posture, static_cast<int>(rideprefs::style.load()), trucks, wheels,
            board::model_id(board::model_selected())};
}
void init() {
    file = skate_dir() + L"\\skater_setup.ini";
    for (int i = 0; i < 2; ++i) book.have[i] = skater::load(file, i, book.of[i]);
    LOGI("skater setup: Jason %s, Lucia %s (plugins\\skate\\skater_setup.ini)", book.have[0] ? "saved" : "new", book.have[1] ? "saved" : "new");
}
void tick(ULONGLONG now) {
    static ULONGLONG next = 0;
    static int who = -1;
    if (now >= next) next = now + 500, who = cardio::playing(g->host);
    skater::Setup s = live();
    const auto act = book.tick(who, s);
    if (act == skater::Book::Do::nothing) return;
    const bool apply = act == skater::Book::Do::apply;
    if (apply) {
        camera::g_goofy.store(s.goofy);
        if (static_cast<int>(rideprefs::style.load()) != s.style) rideprefs::style = static_cast<unsigned>(s.style), rideprefs::dirty = true;
        posture = s.posture, trucks = s.trucks, wheels = s.wheels, send = true;
        for (int i = 0; i < board::model_count(); ++i)
            if (s.board == board::model_id(i) && i != board::model_selected()) board::select_model(i, "skater setup");
    }
    const bool ok = apply || skater::save(file, who, book.of[who]);
    LOGI("skater setup: %s %s: %s, posture %s, %s, trucks %d, wheels %d, board %s%s", skater::kNames[who], apply ? "in use" : "saved",
         s.goofy ? "goofy" : "regular", postures[s.posture], rideprefs::styles[s.style], s.trucks, s.wheels, s.board.c_str(),
         ok ? "" : " (NOT written)");
}
void push(Runtime& r, bool activating) {
    if (!send && !activating) return;
    send = false;
    auto pf = reinterpret_cast<SvSetPostureFn>(GetProcAddress(r.mod, "sv_set_posture"));
    auto ef = reinterpret_cast<SvSetEquipmentFn>(GetProcAddress(r.mod, "sv_set_equipment"));
    uint32_t a = 0, b = 0;
    auto f = [&] {
        if (pf) a = pf(r.rt, static_cast<uint32_t>(posture));
        if (ef) b = ef(r.rt, 0.1f * static_cast<float>(trucks), 0.1f * static_cast<float>(wheels));
    };
    if (!guarded(f)) return runtime_fault("sv_set_posture / sv_set_equipment");
    LOGI("skater: posture %s (%u), trucks %.1f, wheels %.1f (%u)", postures[posture], a, trucks * 0.1, wheels * 0.1, b);
}
}  // namespace skaters

ground::Kind g_ground_kind = ground::Kind::smooth;  // under the board now (ground_tick)

// Pushing costs Leonida's own stamina and makes her sweat (effort_core.hpp). ini skate_stamina, skate_sweat: 1 = as built, 0 = off,
// anything between or above = that much of it.
namespace tire {
constexpr uint64_t kGet = 0x76C5574A88A5E358ull, kMost = 0x49EC11AA34BD501Dull, kChange = 0x3F1794613C2B48ABull;  // h -> f32, h -> f32, h f32 -> b
constexpr uint64_t kRecharge = 0xC5754B5BCBA36066ull;  // _SET_STAMINA_RECHARGE_MULTIPLIER h f32
float left = 1;  // share of her stamina, as of the last look

// On the board the game does not fill it up: it would do so in every frame, and taking that back made the bar twitch.
void recharge(const vise::NativeHandle& ped, float by) {
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_f32(by);
    nat(kRecharge, c, "_SET_STAMINA_RECHARGE_MULTIPLIER");
}

bool look(const vise::NativeHandle& ped, float& have, float& most) {
    vise::NativeCall a, b;
    a.push_handle(ped), b.push_handle(ped);
    if (!nat(kGet, a, "_GET_PED_STAMINA") || !nat(kMost, b, "_GET_PED_MAX_STAMINA")) return false;
    have = a.return_f32(0), most = b.return_f32(0);
    return std::isfinite(have) && std::isfinite(most) && most > 1.0f && have >= 0.0f;
}
void change(const vise::NativeHandle& ped, float by) {
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_f32(by);
    nat(kChange, c, "CHANGE_PED_STAMINA");
}

// `extra` = what a tap in time costs on top of the push (rhythm::cost).
// True: Skate is to see the push button down still, so that a push she began is a whole one.
bool tick(SvPad& run_pad, bool on_board, bool calm, float extra, float dt, ULONGLONG now) {
    bool whole = false;
    static const float cost = std::clamp(static_cast<float>(ini_num(g->ini_path, "skate_stamina", 1)), 0.0f, 3.0f);
    static const float wet = std::clamp(static_cast<float>(ini_num(g->ini_path, "skate_sweat", 1)), 0.0f, 2.0f);
    static effort::Pusher pusher;
    static effort::Sweat sweat;
    static effort::Refill refill;
    static float since_look = 0, tricks_took = 0;
    static bool pushed_since = false, tricked_since = false;
    static bool was_air = false, was_on = false, sweat_off = false;
    static ULONGLONG next_log = 0, next_wet = 0, next_hold = 0;
    static float most = 0, spent = 0, game_gave = 0;
    static vise::NativeHandle held{};  // the game's own refill is off for them
    static int pushes = 0, held_back = 0;
    const float trick = trick_hud::effort_spent() * cost;
    if (!on_board) {
        was_air = false;
        refill = {}, since_look = 0, pushed_since = tricked_since = false;
        sweat.tick({}, 0, false, dt);
        if (std::exchange(was_on, false)) next_log = 0, left = 1;
        if (held.valid()) recharge(held, 1.0f), held = {}, next_hold = 0;
        return false;
    }
    const vise::NativeHandle ped = player_ped();
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    const bool down = ss >= 100u && ss <= 102u, air = ss == 200u || ss == 201u;
    const bool button = (run_pad.buttons & (kXA | kXX)) && !(run_pad.buttons & kXLShoulder);
    since_look += dt;
    if (cost > 0) {
        if (now >= next_hold) {  // now and then again: a respawn or another mod may set it back
            next_hold = now + 1000;
            if (held.valid() && !same(ped, held)) recharge(held, 1.0f);
            recharge(ped, 0.0f), held = ped;
        }
        float have = 0;
        most = 0, left = 1;
        if (look(ped, have, most)) left = std::min(1.0f, have / most);
        else most = 0;
        if (most > 0) {
            const float by = refill.tick(left, button && down, pushed_since, tricked_since, down, since_look);
            if (by < 0) game_gave -= by;
            if (by != 0) change(ped, by * most), left += by;
        }
        since_look = 0, pushed_since = tricked_since = false;
    }
    was_on = true;
    const effort::Out o = pusher.tick(button, down, most > 0 ? left : 1.0f, dt, calm);
    if (o.pushed) {
        ++pushes, pushed_since = true;
        cardio::pushed(g_ground_kind, std::hypot(g->out.velocity.x, g->out.velocity.y));
    }
    if (trick > 0) tricked_since = true;
    if (extra > 0) pushed_since = true;
    if (const float both = (o.pushed ? o.cost * cost : 0.0f) + extra * cost + trick; both > 0 && most > 0) {
        const float t = effort::take(left, both);
        if (t > 0) change(ped, -t * most), left -= t, refill.spent(t), spent += t, tricks_took += t * trick / both;
    }
    if (o.block && most > 0) run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~(kXA | kXX)), ++held_back;
    else whole = o.keep;
    sweat.tick(o, pusher.haste(), was_air && down, dt);
    if (air || down) was_air = air;
    static float ex = NAN, wetness = NAN;
    if (wet > 0 && !sweat_off && now >= next_wet) {
        next_wet = now + 100;
        std::string why;
        if (!skel::exertion(ped.lo, ped.hi, std::min(effort::Sweat::kMost, sweat.level * wet), ex, wetness, why)) {
            sweat_off = true;
            LOGW("sweat: off for this session: %s", why.c_str());
        }
    }
    if (now >= next_log) {
        next_log = now + 10000;
        LOGI("effort: stamina %.0f%% of %.0f, %d pushes and her tricks took %.1f%% (tricks %.1f%%), held back %d ticks, the game gave %.1f%% that was taken back | effort %.2f, the game's exertion %.2f, sweat %.2f",
             left * 100.0f, most, pushes, spent * 100.0f, tricks_took * 100.0f, held_back, game_gave * 100.0f, sweat.level, ex, wetness);
        pushes = held_back = 0, spent = tricks_took = game_gave = 0;
    }
    return whole;
}
}  // namespace tire

// Pushing in rhythm (rhythm_core.hpp): a tap of the push button as her pushing foot comes down carries her a step faster. Holding the
// button stays what it is, and any tap during a push leads to the next one. ini push_rhythm.
namespace beat {
rhythm::Beat her;
float g_drag = 0;  // m/s2, the way back to the steady pace; wx::tick hands it to Skate with the wind
float g_extra = 0;  // share of her stamina a tap in time just cost

// Before tire::tick, with the player's own buttons. True: Skate is to see the push button down, whatever the player does.
bool tick(const SvPad& pad, bool on_board, float dt) {
    static const auto feet = reinterpret_cast<SvGetPushFeetFn>(GetProcAddress(g->run.mod, "sv_get_push_feet"));
    static const auto pace = reinterpret_cast<SvSetPushPaceFn>(GetProcAddress(g->run.mod, "sv_set_push_pace"));
    static const auto add = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(g->run.mod, "sv_add_velocity"));
    static const bool on = ini_num(g->ini_path, "push_rhythm", 1) != 0;
    static const float more = std::clamp(static_cast<float>(ini_num(g->ini_path, "cardio_speed_percent", 8)), 0.0f, 25.0f) * 0.01f;
    static bool told = false;
    static uint32_t steps = 0;
    static float quiet = 9, fastest = 0;
    static int hits = 0, best = 0;
    static std::string taps;
    static float since_tap = 0;
    const bool able = on && feet && pace && add;
    if (!std::exchange(told, true))
        LOGI("push rhythm: %s", able ? "on" : on ? "off, this SkateVRuntime.dll has no sv_get_push_feet / sv_set_push_pace" : "off (ini push_rhythm=0)");
    g_drag = g_extra = 0;
    if (!able || !on_board) {
        her.stop();
        return false;
    }
    float foot[4]{};
    uint32_t seen = 0;
    auto look = [&] { seen = feet(foot); };
    if (!guarded(look)) return runtime_fault("sv_get_push_feet"), false;
    quiet = seen != steps ? 0 : quiet + dt;
    steps = seen;

    int who = 0, level = 0, workouts = 0;
    const float cardio = cardio::record(who, level, workouts) ? push::fitness(level, workouts) : 0.0f;
    const float strength = cardio::strength_record(level, workouts) ? push::fitness(level, workouts) : 0.0f;
    const SvVec3 v = g->out.velocity;
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    rhythm::In in;
    in.button = (pad.buttons & (kXA | kXX)) && !(pad.buttons & kXLShoulder);
    in.roll = ss >= 100u && ss <= 102u && !g->stale_now && !camera::g_yield.load();
    in.down = in.roll && g_ground_kind == ground::Kind::smooth;
    in.fit = tire::left >= effort::kTired;
    in.foot = seen && quiet < .1f && std::isfinite(foot[1] + foot[3]);
    in.height = std::min(foot[1], foot[3]);
    in.speed = std::hypot(v.x, v.y);
    in.steady = push::Nudger::kPushTop * (1 + more * cardio);
    in.top = rhythm::top(cardio, strength);
    const bool was = her.going();
    const rhythm::Out o = her.tick(in, dt);
    g_drag = o.drag;
    if (o.hit) g_extra = rhythm::cost(her.step(), cardio);
    if (o.tap || o.hit) {  // where the taps came, for the log: seconds after her last landing, * = in time
        if (taps.size() < 400) taps += o.tap && o.late < rhythm::kGoes ? std::format(" {:.2f}", o.late) : o.tap ? " first" : "";
        if (o.hit) taps += '*';
    }
    since_tap = o.tap ? 0 : since_tap + dt;
    if (!taps.empty() && (since_tap > 2 || taps.size() > 200)) {
        LOGI("push rhythm: taps after her landings:%s", taps.c_str());
        taps.clear();
    }
    if (o.hit) ++hits, best = std::max(best, her.step());
    if (her.going()) fastest = std::max(fastest, in.speed);
    if (o.pace > 1) {
        auto f = [&] { pace(o.pace); };
        if (!guarded(f)) return runtime_fault("sv_set_push_pace"), false;
    }
    if (o.add > 0 && in.speed > 1) {
        const SvVec3 dv{v.x / in.speed * o.add, v.y / in.speed * o.add, 0};
        auto f = [&] { add(g->run.rt, &dv, 1u); };
        if (!guarded(f)) return runtime_fault("sv_add_velocity"), false;
    }
    if (was && !her.going()) {
        LOGI("push rhythm: over: %d taps in time, step %d of %d, fastest %.1f mph (cardio %.0f%%, strength %.0f%%: top %.1f, holding %.1f)", hits, best,
             rhythm::kSteps, fastest / rhythm::kMph, cardio * 100.0f, strength * 100.0f, in.top / rhythm::kMph, in.steady / rhythm::kMph);
        hits = best = 0, fastest = 0;
    }
    return o.hold;
}
}  // namespace beat

// Cardio: a slightly higher top speed while pushing (push_core.hpp). Never slower than Skate's own.
void cardio_speed_tick(const SvPad& pad, ULONGLONG now) {
    static push::Nudger nudger;
    static const float most = std::clamp(static_cast<float>(ini_num(g->ini_path, "cardio_speed_percent", 8)), 0.0f, 25.0f) * 0.01f;
    static ULONGLONG told_ride = 0;
    int who = 0, level = 0, workouts = 0;
    if (!(most > 0.0f) || !cardio::record(who, level, workouts)) return;
    const float gain = tire::left < effort::kTired ? 0.0f : most * push::fitness(level, workouts);  // out of breath: Skate's own speed
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    const bool pushing = (pad.buttons & (kXA | kXX)) && !(pad.buttons & kXLShoulder);
    const SvVec3 v = g->out.velocity;
    const float add = nudger.tick(pushing, ss >= 100u && ss <= 102u && !camera::g_yield.load(), v.x, v.y, v.z, gain, now);
    if (!(add > 0.0f)) return;
    static auto fn = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(g->run.mod, "sv_add_velocity"));
    if (!fn) return;
    const float k = add / std::hypot(v.x, v.y);
    const SvVec3 dv{v.x * k, v.y * k, 0.0f};
    uint32_t ret = 0;
    auto f = [&] { ret = fn(g->run.rt, &dv, 1u); };
    if (!guarded(f)) return runtime_fault("sv_add_velocity");
    if (told_ride != g->active_since)
        LOGI("cardio speed: %s at level %d with %d workouts: top speed +%.1f%%, %.2f m/s now (sv_add_velocity -> %u)",
             skater::kNames[who], level + 1, workouts, gain * 100.0f, std::hypot(v.x, v.y), ret);
    told_ride = g->active_since;
}

// Grass, dirt and gravel slow the board (ground_core.hpp). What is under it comes from the triangles Skate rides on, whose number
// world_cache sets by the map's own surface; where those have none, Leonida is asked. ini [Ride] GroundSlow 0..3 (Settings), and
// per kind ground_rough / ground_loose / ground_grass / ground_sand, ground_shake: 1 = as built, 0 = off, more = harder.
bool ground_ask(const SvVec3& at, ground::Kind& kind, const char*& name, uint32_t& id) {
    Runtime& r = g->run;
    static bool gta_off = false;
    if (r.ground_at) {
        SvGround gr{};
        gr.size = sizeof(gr);
        uint32_t got = 0;
        auto f = [&] { got = r.ground_at(r.rt, &at, 0.6f, &gr); };
        if (!guarded(f)) return runtime_fault("sv_ground_at"), false;
        if (got && gr.material) return kind = ground::kind_of(id = gr.material), name = "the map", true;
    }
    if (gta_off) return false;
    Out16 z{}, mat{}, flags{};
    z.v[0] = NAN;
    vise::NativeCall c;
    c.push_vec3({at.x, at.y, at.z + 0.3f});
    c.push_i32(1), c.push_i32(0);  // the map only
    c.push_u64(reinterpret_cast<uint64_t>(&z));
    c.push_u64(reinterpret_cast<uint64_t>(&mat));
    c.push_u64(reinterpret_cast<uint64_t>(&flags));
    if (!nat(nh::GET_GROUND_Z_AND_MATERIAL, c, "_GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD")) return gta_off = true, false;
    if (!c.return_bool(0) || !std::isfinite(z.v[0])) return false;
    if (std::fabs(at.z - z.v[0]) > 0.3f) return kind = ground::Kind::smooth, name = "something on the ground", id = 0, true;
    uint32_t hash = 0;
    std::memcpy(&hash, &mat.v[0], 4);
    const std::string_view n = ground::from_script(hash);
    if (n.empty()) return false;
    return id = ground::id_of(n), kind = ground::kind_of(id), name = n.data(), true;
}

void ground_tick(const SvPad& pad, float dt, ULONGLONG now) {
    static ground::Slow slow;
    static const float per[ground::kKinds] = {0, static_cast<float>(std::clamp(ini_num(g->ini_path, "ground_rough", 1), 0.0, 5.0)),
                                 static_cast<float>(std::clamp(ini_num(g->ini_path, "ground_loose", 1), 0.0, 5.0)),
                                 static_cast<float>(std::clamp(ini_num(g->ini_path, "ground_grass", 1), 0.0, 5.0)),
                                 static_cast<float>(std::clamp(ini_num(g->ini_path, "ground_sand", 1), 0.0, 5.0))};
    static const float shakes = static_cast<float>(std::clamp(ini_num(g->ini_path, "ground_shake", 1), 0.0, 3.0));
    static ULONGLONG next = 0, told = 0;
    static int kind_told = -1, level_told = -1, lines = 0;
    static float from = 0;
    static uint8_t under = 0;
    const int level = rideprefs::ground.load();
    if (level != level_told) LOGI("ground: %s (rough x%.2f, loose x%.2f, grass x%.2f, sand x%.2f)", rideprefs::grounds[level], per[1], per[2], per[3], per[4]), level_told = level;
    for (int i = 0; i < ground::kKinds; ++i) slow.strength[i] = per[i] * ground::kLevels[level], slow.hold[i] = per[i] * ground::hold_level(level, static_cast<ground::Kind>(i));
    ground::In in;
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    in.wheels_down = level > 0 && ss >= 100u && ss <= 102u && !g->stale_now;
    in.pushing = (pad.buttons & (kXA | kXX)) && !(pad.buttons & kXLShoulder);
    const SvVec3 v = g->out.velocity;
    in.vx = v.x, in.vy = v.y, in.vz = v.z;
    const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (in.wheels_down && now >= next) {
        next = now + 50;
        const char* name = "";
        uint32_t id = 0;
        in.known = ground_ask(g->out.board_position, in.kind, name, id);
        if (!g->run.live()) return;
        if (in.known) under = static_cast<uint8_t>(id);
        if (in.known && static_cast<int>(in.kind) != kind_told && lines < 200 && now - told > 300) {
            LOGI("ground: %s (number %u, from %s) at %.1f m/s; it took %.1f m/s of speed on the one before", ground::kNames[static_cast<int>(in.kind)],
                 id, name, speed, slow.given - from);
            kind_told = static_cast<int>(in.kind), told = now, from = slow.given, ++lines;
        }
    }
    const float by = slow.tick(in, dt);
    g_ground_kind = in.wheels_down ? slow.kind : ground::Kind::smooth;
    litter::set_ground(g_ground_kind == ground::Kind::smooth ? 0 : ground::bite(under) * ground::kLevels[level], g_ground_kind == ground::Kind::rough ? "a cobble" : "a stone in the dirt");
    camera::g_shake.store(slow.shake(speed) * shakes);
    if (!(by < 0) || !(speed > 0.02f)) return;
    static auto fn = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(g->run.mod, "sv_add_velocity"));
    if (!fn) return;
    const SvVec3 dv{v.x / speed * by, v.y / speed * by, v.z / speed * by};
    auto f = [&] { fn(g->run.rt, &dv, 1u); };
    if (!guarded(f)) runtime_fault("sv_add_velocity");
}

// Wet roads, snow and wind (weather_core.hpp): less hold and a little drag on wet ground, far less hold on snow, wind that pushes back
// or helps. All are the game's own numbers, read only; under a roof (a line straight up to the map) it is dry, bare and calm.
// ini wet_ground, snow, wind.
namespace wx {
using SetFn = SvSetRideWeatherFn;
bool g_snow = false;                                    // snow lies where she is
constexpr uint64_t kWindSpeed = 0xFBEEAF5B004818B1ull;  // GET_WIND_SPEED -> f32

bool read(uintptr_t at, void* to, size_t n) {
    SIZE_T got = 0;
    return at >= 0x10000u && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n, &got) && got == n;
}

void tick(float dt, ULONGLONG now) {
    static const SetFn set = reinterpret_cast<SetFn>(GetProcAddress(g->run.mod, "sv_set_ride_weather"));
    static weather::Ride ride = [] {
        weather::Ride r;
        r.wet_by = static_cast<float>(std::clamp(ini_num(g->ini_path, "wet_ground", 1), 0.0, 2.0));
        r.snow_by = static_cast<float>(std::clamp(ini_num(g->ini_path, "snow", 1), 0.0, 2.0));
        r.wind_by = static_cast<float>(std::clamp(ini_num(g->ini_path, "wind", 1), 0.0, 2.0));
        return r;
    }();
    static weather::In in;
    static ULONGLONG next = 0, next_log = 0;
    static float grip = 1, pull = 0, game_wind = 0;
    static bool wet_off = false, wind_off = false, snow_off = false, told = false;
    static int odd = 0;
    if (!told) {
        told = true;
        if (!set) LOGW("weather: off, this SkateVRuntime.dll has no sv_set_ride_weather");
        else LOGI("weather: wet ground x%.2f, snow x%.2f, wind x%.2f", ride.wet_by, ride.snow_by, ride.wind_by);
    }
    if (!set) return;
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    const bool down = ss >= 100u && ss <= 102u && !g->stale_now, air = ss == 200u || ss == 201u;
    if (now >= next) {
        next = now + 250;
        const uintptr_t image = board::game_image();
        if (!wet_off && !weather::read_wet(read, image, in.wet)) in.wet = 0, wet_off = true, LOGW("weather: the wetness of the roads can't be read: off");
        const bool lay = in.snow;
        if (!snow_off && !weather::read_snow(read, image, in.snow)) in.snow = false, snow_off = true, LOGW("weather: whether snow lies can't be read: off");
        if (in.snow != lay) LOGI("weather: %s", in.snow ? "snow lies on the ground" : "no snow on the ground any more");
        if (!wind_off) {
            vise::NativeCall c;
            if (!weather::read_wind(read, image, in.air) || !nat(kWindSpeed, c, "GET_WIND_SPEED")) odd = 20;
            else game_wind = c.return_f32(0), odd = weather::agrees(in.air, game_wind) ? 0 : odd + 1;
            if (odd) in.air = {};
            if (odd >= 20) wind_off = true, LOGW("weather: the way the wind blows can't be read (GET_WIND_SPEED %.1f m/s): wind off", game_wind);
        }
        if (in.wet > 0 || in.snow || weather::length(in.air) > weather::kCalm) {
            const SvVec3 p = g->out.board_position;
            fall::Vel normal{};
            in.roof = bail::line(player_ped(), {p.x, p.y, p.z + .6f}, {p.x, p.y, p.z + 60}, 1, nullptr, normal);
        } else {
            in.roof = false;
        }
        g_snow = in.snow && !in.roof;
    }
    in.vx = g->out.velocity.x, in.vy = g->out.velocity.y;
    ride.tick(in, dt);
    g_ride_wet = ride.wet, g_wet_by = ride.wet_by;
    const float want_grip = down || air ? ride.grip : 1, want_pull = down ? std::max(ride.pull - beat::g_drag, -4.0f) : 0;
    const auto moved = [](float a, float b, float rest) { return a != b && (a == rest || std::fabs(a - b) > .01f); };
    if (moved(want_grip, grip, 1) || moved(want_pull, pull, 0)) {
        uint32_t ok = 0;
        auto f = [&] { ok = set(want_grip, want_pull); };
        if (!guarded(f)) return runtime_fault("sv_set_ride_weather");
        if (ok) grip = want_grip, pull = want_pull;
    }
    if (now >= next_log && down && (grip != 1 || pull != 0 || in.roof)) {
        next_log = now + 10000;
        LOGI("weather: road %.0f%% wet%s, wind %.1f m/s (%.1f, %.1f)%s: grip %.2f, %+.2f m/s2 at %.1f m/s", in.wet * 100.0f, in.snow ? ", snow" : "", game_wind, in.air.x, in.air.y,
             in.roof ? ", under a roof" : "", grip, pull, std::hypot(in.vx, in.vy));
    }
}
}  // namespace wx

// Tracks from the board wherever a car leaves some (board_tracks_core.hpp). ini tracks.
namespace tracks {
using namespace btracks;
using AddFn = void (*)(Point*);
using LookFn = const Record* (*)(uint32_t, uint32_t, int32_t);

// In the snow: where the trucks are, for Dynamic Weather & Seasons, which draws the wheels' tracks there.
void in_snow(const Feet& f, ULONGLONG now) {
    static Page* page = [] {
        const std::wstring name = L"Local\\DWSBoard-" + std::to_wstring(GetCurrentProcessId());
        const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, name.c_str());
        auto* p = map ? static_cast<Page*>(MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(Page))) : nullptr;
        if (!p) LOGW("tracks: no page for the weather mod (error %lu): none in the snow", GetLastError());
        return p;
    }();
    static bool told = false;
    if (!page) return;
    if (!told) {
        told = true;
        const bool there = std::atomic_ref(page->magic).load() == 0x42445744u;
        LOGI("tracks: snow: %s", there ? "the weather mod draws the board's" : "this Dynamic Weather & Seasons does not know the board, no tracks in it");
    }
    std::atomic_ref turn(page->turn);
    turn.fetch_add(1, std::memory_order_acq_rel);
    std::atomic_ref(page->at_ms).store(now, std::memory_order_relaxed);
    std::atomic_ref(page->touch).store((f.on[0] ? 1u : 0u) | (f.on[1] ? 2u : 0u), std::memory_order_relaxed);
    for (int i = 0; i < 2; ++i) {
        std::atomic_ref(page->at[i][0]).store(f.truck[i].x, std::memory_order_relaxed);
        std::atomic_ref(page->at[i][1]).store(f.truck[i].y, std::memory_order_relaxed);
        std::atomic_ref(page->at[i][2]).store(f.truck[i].z, std::memory_order_relaxed);
    }
    turn.fetch_add(1, std::memory_order_release);
}

// The map's ground under `at` as Leonida names it (joaat); 0: something else is there, or nothing.
uint32_t ground_name(const Vec& at) {
    Out16 z{}, mat{}, flags{};
    z.v[0] = NAN;
    vise::NativeCall c;
    c.push_vec3({at.x, at.y, at.z + 0.3f});
    c.push_i32(1), c.push_i32(0);
    c.push_u64(reinterpret_cast<uint64_t>(&z));
    c.push_u64(reinterpret_cast<uint64_t>(&mat));
    c.push_u64(reinterpret_cast<uint64_t>(&flags));
    if (!nat(nh::GET_GROUND_Z_AND_MATERIAL, c, "_GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD") || !c.return_bool(0) || !std::isfinite(z.v[0]) || std::fabs(at.z - z.v[0]) > 0.25f) return 0;
    uint32_t name = 0;
    std::memcpy(&name, &mat.v[0], 4);
    return name;
}

void tick(ULONGLONG now) {
    static const bool on = ini_num(g->ini_path, "tracks", 1) > 0;
    static const uintptr_t image = board::game_image();
    static bool off = [] {  // the game's functions, only if they are the ones that are known
        if (!on) return LOGI("tracks: off (ini tracks=0)"), true;
        uint8_t a[sizeof kAddCode]{}, b[sizeof kLookCode]{};
        if (image && wx::read(image + kAdd, a, sizeof a) && wx::read(image + kLook, b, sizeof b) && !std::memcmp(a, kAddCode, sizeof a) && !std::memcmp(b, kLookCode, sizeof b))
            return LOGI("tracks: the game's own wheel tracks are used"), false;
        return LOGW("tracks: the game's wheel tracks are not where they are known to be: only in snow"), true;
    }();
    static std::unordered_map<uint32_t, Ground> grounds;
    static std::array<Trail, 4> trails;
    static uint64_t next_id = reinterpret_cast<uint64_t>(&trails) << 8;  // like the game's own: numbers no other track has
    static Ground ground;
    static Record rec;
    static Style look_of;
    static bool takes = false, wet = false;
    static uint32_t name = 0;
    static ULONGLONG next = 0, last = 0;
    static int lines = 0;
    if (!on) return;
    if (now - last > 250) trails = {}, name = 0, takes = false, next = 0;
    last = now;
    const SvOutput& o = g->out;
    const uint32_t ss = g->life_have ? g->life.skate_state : 0;
    const float q[4] = {o.board_rotation.x, o.board_rotation.y, o.board_rotation.z, o.board_rotation.w}, along[3] = {0, -1, 0}, above[3] = {0, 0, 1};
    float n[3], u[3];
    blend::rotate(q, along, n), blend::rotate(q, above, u);
    const Board b{{o.board_position.x, o.board_position.y, o.board_position.z}, {n[0], n[1], n[2]}, {u[0], u[1], u[2]}, {o.velocity.x, o.velocity.y, o.velocity.z},
                  ss >= 100u && ss <= 102u && !g->stale_now};
    const Feet f = feet(b);
    if (!std::isfinite(length(f.truck[0]) + length(f.truck[1]) + f.slip)) return;
    if (wx::g_snow) {
        trails = {}, name = 0, takes = false, next = 0;
        return in_snow(f, now);
    }
    if (off) return;
    if (b.down && now >= next) {
        next = now + 50;
        const uint32_t is = ground_name(b.at - f.normal * kUnder);
        float road = 0, from = 0;
        const bool soaked = weather::read_wet(wx::read, image, road) && wx::read(image + kWetFrom, &from, 4) && road >= (from > 0 && from <= 1 ? from : .35f);
        if (is != name || soaked != wet) {
            name = is, wet = soaked, takes = false;
            auto it = grounds.find(is);
            if (is && it == grounds.end()) {
                Ground found;
                if (!find_ground(wx::read, ground::joaat, image, is, found)) return off = true, trails = {}, LOGW("tracks: the table of the grounds can't be read: only in snow");
                it = grounds.emplace(is, found).first;
            }
            if (is && it->second.group >= 0) {
                ground = it->second;
                const Record* r = nullptr;
                auto look = [&] { r = reinterpret_cast<LookFn>(image + kLook)(kTyre, wet ? kWet : kDry, ground.group); };
                if (!guarded(look)) return off = true, trails = {}, LOGW("tracks: the game's table of tracks failed: only in snow");
                takes = r && wx::read(reinterpret_cast<uintptr_t>(r), &rec, sizeof rec) && rec.look && rec.life > 0 && rec.life < 3600 && rec.width > 0 && rec.width < 10;
                if (takes && !look_ready(wx::read, image, (look_of = style(rec)).look)) {
                    static int told = 0;
                    if (told++ < 5) LOGW("tracks: the game does not have look %08X at hand, %08X instead", look_of.look, rec.look);
                    look_of = plain_style(rec);
                }
            }
            if (is && lines < 60) {
                ++lines;
                const std::string_view s = ground::from_script(is);
                LOGI("tracks: on %.*s%s: %s (group %d, look %08X for %08X, %.1f cm)", static_cast<int>(s.size()), s.data(), wet ? ", wet" : "",
                     !takes ? "cars leave none of this kind, so none" : strength(rec, 0) > 0 ? "from rolling and sliding" : "from sliding", ground.group, takes ? look_of.look : 0, takes ? rec.look : 0, takes ? look_of.width * 100 : 0.0f);
            }
        }
    }
    const float strong = takes ? strength(rec, f.slip) : 0;
    for (int i = 0; i < 4; ++i) {
        if (!trails[i].due(strong > 0 && f.on[i / 2], look_of.look, f.wheel[i], next_id)) continue;
        static Point p;
        fill(p, rec, look_of, ground, trails[i].id, f.wheel[i], f.normal, strong);
        auto add = [&] { reinterpret_cast<AddFn>(image + kAdd)(&p); };
        if (!guarded(add)) return off = true, LOGW("tracks: the game took no track from the board: only in snow");
    }
}
}  // namespace tracks

void skate_tick(const SvPad& pad, float dt) {
    Runtime& r = g->run;
    if (g->skate == SkateState::off) {
        // Keep the runtime's working set around the player (SK8V lifecycle track, every 250 ms).
        if (r.live() && r.track && !walk::ghost() && GetTickCount64() >= g->next_track) {
            g->next_track = GetTickCount64() + 250;
            const vise::NativeHandle ped = player_ped();
            const vise::Vec3 at = coords(ped);
            if (std::isfinite(at.x + at.y + at.z)) {
                // 2026-12-09 lifecycle: flag bit 0 = in a vehicle (SK8V host Track: the runtime keeps the working set
                // but does not count it as a place to enter); the position is the ground under the player there
                vise::NativeCall c;
                c.push_handle(ped);
                c.push_bool(false);
                c.push_bool(false);
                c.push_bool(true);
                const bool in_veh = nat(nh::IS_PED_IN_ANY_VEHICLE, c, "IS_PED_IN_ANY_VEHICLE") && c.return_bool(0);
                float gz = at.z - g->cfg.ped_z_offset;
                if (in_veh) {
                    float pz = NAN;
                    if (ground_probe(at.x, at.y, at.z + 1.0f, pz, nullptr)) gz = pz;
                }
                SvLifecycleTrack t{};
                t.size = sizeof(t);
                t.flags = in_veh ? 1u : 0u;
                t.position = {at.x, at.y, gz};
                t.heading_degrees = heading_rad(ped) * kRadToDeg;
                auto f = [&] { r.track(r.rt, &t); };
                if (!g->life_track_t0) {
                    g->life_track_t0 = GetTickCount64();
                    LOGI("lifecycle: first sv_lifecycle_track at (%.1f, %.1f, %.1f)%s: the runtime prepares the Skate "
                         "session in the background",
                         t.position.x, t.position.y, t.position.z, in_veh ? " (in a vehicle)" : "");
                }
                if (!guarded(f)) runtime_fault("sv_lifecycle_track");
                if (in_veh != g->life_in_vehicle) {
                    g->life_in_vehicle = in_veh;
                    LOGI("lifecycle: track flags %u (%s)", t.flags, in_veh ? "in a vehicle" : "on foot");
                }
            }
        }
        return;
    }
    if (!r.live()) return stop_skating("runtime gone");
    if(rideclip::handed_off || photo_guard::live.active)return;
    if(rideclip::playing && audio_out::game_paused()){
        rideclip::edge=0;
        return;
    }
    const vise::NativeHandle ped = player_ped();
    if (const char* why = blocked(ped)) return stop_skating(why);
    if (g->cfg.suppress_controls) suppress_controls(g->cfg.camera);
    // Measure actual script update intervals separately from the game's
    // time scale. Fixed storage keeps allocations out of this hot path.
    auto pacing=[](float wall,int mode){
        static int prior=-1,n=0;
        static float elapsed=0,ms[1024];
        if(mode!=prior || !(wall>0 && wall<1.f)){
            prior=mode;n=0;elapsed=0;return;
        }
        ms[n++]=wall*1000;
        elapsed+=wall;
        if(elapsed>=5 || n==1024){
            std::sort(ms,ms+n);
            LOGI("Pacing: %s %d updates, interval ms median %.2f p95 %.2f p99 %.2f max %.2f",
                mode==0?"ride":mode==1?"replay":mode==2?"quarter":"paused",
                n,ms[n/2],ms[n*95/100],ms[n*99/100],ms[n-1]);
            elapsed=0;n=0;
        }
    };
    auto& flight=rideclip::flight;
    if(flight.on){
        auto& o=g->out;
        if(!flight.leaving) flight.move(o,dt);
        const auto at=o.skater_position;
        if(!std::isfinite(at.x+at.y+at.z+flight.facing)) return stop_skating("invalid flight pose");
        place_ped(ped,{at.x,at.y,at.z+g->cfg.ped_z_offset});
        set_heading(ped,flight.facing);
        cam_update(o);
        if(!flight.leaving) return;
        // Activation accepts only READY. Never block the script waiting on the worker.
        const auto nowMs=GetTickCount64();
        if(!flight.suspended){
            uint32_t ok=0;
            auto suspend=[&]{ok=r.deactivate(r.rt);};
            if(!guarded(suspend) || !ok) return stop_skating("noclip suspend failed");
            flight.suspended=nowMs;
            return;
        }
        if(nowMs-flight.suspended>5000) return stop_skating("noclip resume timeout");
        SvOutput state{};
        if(!rt_output(state) || state.status!=SV_STATUS_READY) return;
        SvSpawn sp{};
        sp.size=sizeof(sp); sp.position=at;
        sp.heading_degrees=flight.az*kRadToDeg;
        sp.aspect_ratio=g->cfg.aspect;
        uint32_t ok=0;
        auto resume=[&]{ok=r.activate(r.rt,&sp);};
        if(!guarded(resume) || !ok) return stop_skating("noclip resume failed");
        g->spawn_at={at.x,at.y,at.z};
        g->stale_skips=0; g->guard={}; g->life_session=false;
        g->skate=SkateState::activating; g->skate_since=nowMs;
        flight={};
        rideclip::clear();
        rideclip::waiting=true;
        LOGI("Skate noclip OFF: restarting at %.2f %.2f %.2f",at.x,at.y,at.z);
        return;
    }
    if(g->skate==SkateState::active && rideclip::update(dt)){
        pacing(g->last_wall_dt,rideclip::paused?3:rideclip::rate==.25f?2:1);
        rideclip::sample(rideclip::index,rideclip::cursor);
        const auto& frame=rideclip::display;
        g->out=frame.out;
        auto pos=g->out.skater_position;
        place_ped(ped,{pos.x,pos.y,pos.z+g->cfg.ped_z_offset});
        set_heading(ped,frame.heading);
        cam_update(g->out);
        return;
    }
    SvInput in{};
    in.size = sizeof(in);
    in.dt_seconds = dt;
    in.aspect_ratio = g->cfg.aspect;
    in.pad = pad;
    uint32_t stepped = 0;
    auto f = [&] { stepped = r.step(r.rt, &in); };
    if (!guarded(f)) return runtime_fault("sv_step"), stop_skating("sv_step faulted");
    SvOutput& o = g->out;
    if (!rt_output(o,rideclip::smoothing.load())) return;
    const ULONGLONG now = GetTickCount64();
    if (o.status == SV_STATUS_ERROR) {
        LOGW("runtime error: %s", rt_status_text().c_str());
        stop_skating("runtime error");
        recover_runtime("after the error stop");  // 0.8.3: next start works without a game restart
        return;
    }
    if (o.status != SV_STATUS_ACTIVE) {
        marker::on_inactive();
        if (now - g->skate_since > 30000) stop_skating("activation took over 30 s");
        return;
    }
    rideprefs::apply(r,g->skate == SkateState::activating);
    skaters::push(r, g->skate == SkateState::activating);
    if (g->skate == SkateState::active) cardio_speed_tick(pad, now), ground_tick(pad, dt, now), wx::tick(dt, now), tracks::tick(now);
    if (g->skate == SkateState::activating) {
        g->skate = SkateState::active;
        g->active_since = now;
        LOGI("skating: runtime ACTIVE after %llu ms", now - g->skate_since);
        transition::mark("runtime ACTIVE");  // 2026-12-09 transition
        if (std::exchange(g_air.on, false)) {
            static auto fn = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(r.mod, "sv_add_velocity"));
            const SvVec3 dv{g_air.v.x, g_air.v.y, g_air.v.z - 9.8f * static_cast<float>(now - g_air.at) * 0.001f};
            uint32_t ret = 0;
            auto f = [&] { ret = fn(r.rt, &dv, 0u); };
            if (fn && !guarded(f)) return runtime_fault("sv_add_velocity");
            LOGI("skating: in the air with (%.2f, %.2f, %.2f) m/s -> %u", dv.x, dv.y, dv.z, ret);
        }
        if (g_active_note) {  // 2026-12-11 teleport: read back the arrival (on the board = sv_request_activate)
            LOGI("%s: skating standing (lifecycle %s, board %s, Skate state %s; output state '%s') at (%.2f, %.2f, %.2f)",
                 g_active_note, g->life_have ? life_phase_name(g->life.phase) : "?",
                 g->life_have ? possession_name(g->life.board_possession) : "?",
                 g->life_have ? skate_state_name(g->life.skate_state) : "?", o.state_utf8, o.skater_position.x,
                 o.skater_position.y, o.skater_position.z);
            g_active_note = nullptr;
        }
    }
    const SvVec3 p = o.skater_position;
    g->stale_now = false;
    // 0.7.1: right after ACTIVE, a skater far from the spawn point is an output from before the activation (2026-12-08:
    // tick 103 still at the fall position z -3.11 while the runtime logged "activated ... at 1.81"): don't place the
    // ped there (the fine grid and the fall guard would take it as the skater).
    if (now - g->active_since < g->cfg.stale_output_ms && std::isfinite(g->spawn_at.x) && std::isfinite(p.x + p.y + p.z)) {
        const float dx = p.x - g->spawn_at.x, dy = p.y - g->spawn_at.y, dz = p.z - g->spawn_at.z;
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (g->old_place.stale(d, g->cfg.stale_output_m, now - g->active_since, g->cfg.stale_output_ms)) {
            if (g->stale_skips++ == 0)
                LOGW("skating: output tick %llu has the skater at (%.2f, %.2f, %.2f), %.1f m from the spawn point %llu ms "
                     "after ACTIVE: ignored as stale (ped / fall guard not updated; ini stale_output_m / _ms)",
                     static_cast<unsigned long long>(o.tick), p.x, p.y, p.z, d, now - g->active_since);
            g->out.skater_position = {g->spawn_at.x, g->spawn_at.y, g->spawn_at.z};
            g->stale_now = true;  // the body pose skips this tick too (its matrices are at the old place)
            return;
        }
        if (g->stale_skips) {
            LOGI("skating: skater at the spawn point after %u stale outputs (%llu ms after ACTIVE)", g->stale_skips,
                 now - g->active_since);
            g->stale_skips = 0;
        }
    }
    // After a fall the first outputs still are that fall: lying where it ended, facing the old way. Leonida's own animation
    // stays until the new ride's first pose.
    if (g->old_fall.stale(o.state_utf8, now - g->active_since, g->cfg.stale_output_ms)) {
        if (!std::exchange(g->old_fall.said, true))
            LOGI("skating: output still '%s' at (%.2f, %.2f, %.2f) from before this start: ignored", o.state_utf8, p.x, p.y, p.z);
        if (std::isfinite(g->spawn_at.x)) g->out.skater_position = {g->spawn_at.x, g->spawn_at.y, g->spawn_at.z};
        g->stale_now = true;
        return;
    }
    {  // 0.5.0 session markers: place chord -> tile; skater jump -> resample at the new spot (marker.cpp)
        const marker::Step ms = marker::on_active(pad, o, marker_current(), g->cfg.probe_up);
        if(ms.placed && !marker::last_place_doubtful())forge::spot.valid=false;
        if (ms.teleport) {
            g_goto_teleported = true;
            const vise::Vec3 c{ms.x, ms.y, p.z};
            sample_begin("teleport (marker return?)", &c, ms.probe_z);
        }
    }
    if (bail::splash(o, ped, now)) return;
    if (bail::check(o, ped, now, (pad.buttons & kXY) != 0)) return;  // 2026-12-09 bail handoff: Wipeout -> Leonida ragdoll (skating stopped)
    if (std::isfinite(p.x + p.y + p.z)) {
        // SK8V (no pose hook): GTA ped forward is opposite Skate's skater heading; degrees -> radians.
        // 2026-12-10 gun aim: the ped root turns toward the aim (pose bones stay world-true: they are built against
        // the ped's matrix), so a 360 under aim no longer twists GTA's aim pose through 180
        // 2026-12-10 (user: the minimap arrow did not match the body, so the hand-off to GTA turned): riding = the board's
        // nose (runtime board_rotation, q*(0,1,0)); walking (Biped / off the board) = Skate's pelvis facing.
        // The pose is world-true, so only the ped root (minimap, GTA's hand-off) changes. ini ped_heading_body=0: as 0.9.
        float base = wrap_pi((o.skater_heading_degrees + 180.0f) * kDegToRad);
        if (g->cfg.ped_heading_from_body) {
            const bool walking = life_off_board() || std::strncmp(o.state_utf8, "Biped", 5) == 0;
            float body = 0.0f;
            if (walking) {
                const bool ok = pose::body_heading(body);
                if (ok) base = body;
                static ULONGLONG next_walk_log = 0;  // 2026-12-10: the walking arrow did not turn: what feeds it
                if (GetTickCount64() >= next_walk_log) {
                    next_walk_log = GetTickCount64() + 1000;
                    LOGI("ped facing (walking, state %s): pelvis %s %.1f deg, Skate heading+180 %.1f deg -> %.1f deg", o.state_utf8,
                         ok ? "ok" : "STALE", body * kRadToDeg, wrap_pi((o.skater_heading_degrees + 180.0f) * kDegToRad) * kRadToDeg,
                         base * kRadToDeg);
                }
            } else {
                const SvQuat& q = o.board_rotation;
                const float v[3] = {0.0f, 1.0f, 0.0f};  // the nose: -Y pointed the minimap arrow backwards (user 2026-12-10)
                // q * v * conj(q), q = (x, y, z, w)
                const float tx = 2.0f * (q.y * v[2] - q.z * v[1]), ty = 2.0f * (q.z * v[0] - q.x * v[2]),
                            tz = 2.0f * (q.x * v[1] - q.y * v[0]);
                const float nx = v[0] + q.w * tx + (q.y * tz - q.z * ty), ny = v[1] + q.w * ty + (q.z * tx - q.x * tz);
                if (std::isfinite(nx + ny) && nx * nx + ny * ny > 1e-4f) base = std::atan2(-nx, ny);
            }
        }
        const float hdg = wrap_pi(base + gun::face_aim(base, dt));
        pacing(g->last_wall_dt,0);
        rideclip::live(o,hdg,dt);
        static uint64_t start_ms=0,first_tick=0,prior_tick=0;
        static unsigned samples=0,duplicate=0;
        if(!start_ms || o.tick<prior_tick || rideclip::count==1 || now-start_ms>5500){
            start_ms=now; first_tick=o.tick; samples=duplicate=0;
        }else{
            ++samples;
            if(o.tick==prior_tick)++duplicate;
            if(now-start_ms>=5000){
                const double hz=1000.0/double(now-start_ms);
                LOGI("Motion: physics %.1f Hz, host %.1f Hz, repeated samples %u/%u, smoothing %s",
                     double(o.tick-first_tick)*hz,samples*hz,duplicate,samples,rideclip::smoothing.load()?"on":"off");
                start_ms=now;first_tick=o.tick;samples=duplicate=0;
            }
        }
        prior_tick=o.tick;
        const auto drawn=rideclip::visual ? rideclip::display.out.skater_position:p;
        const float facing=rideclip::visual ? rideclip::display.heading:hdg;
        // 2026-12-09 anim-inject: while aiming (and with ainj_matrix_place) ainj moves the ped by its matrix (then
        // no teleport natives this tick). The secmo placement modes / forced update were deleted 2026-12-10 (review S12).
        if (!ainj::place(ped, {drawn.x, drawn.y, drawn.z + g->cfg.ped_z_offset}, facing)) {
            place_ped(ped, {drawn.x, drawn.y, drawn.z + g->cfg.ped_z_offset});
            set_heading(ped, facing);
        } else if (camera::g_phone_camera.load() || camera::g_phone.load()) {
            // Her matrix alone tells the game's world nothing: it goes on drawing her where it last heard of her, and once
            // that is out of the picture not at all. SET_ENTITY_HEADING ends in 0xA9AE40, which puts her in it anew, and
            // unlike SET_ENTITY_COORDS leaves her tasks (the phone) alone.
            set_heading(ped, facing);
            if (std::exchange(g_phone_unseen, false)) place_ped(ped, {drawn.x, drawn.y, drawn.z + g->cfg.ped_z_offset});
        }
    }
    cam_update(rideclip::visual ? rideclip::display.out:o);
    fall_guard_tick(o, dt);  // 0.6.0: may stop skating (respawn); nothing below uses runtime state
    if (g->skate == SkateState::off) return;
    if (now >= g->next_out_log) {
        g->next_out_log = now + 2000;
        const vise::Vec3 at = coords(ped);
        LOGI("skating: tick %llu state '%s' skater (%.2f, %.2f, %.2f) heading %.1f deg, ped (%.2f, %.2f, %.2f), dt %.4f "
             "(frame %.4f wall %.4f), stepped %u",
             static_cast<unsigned long long>(o.tick), o.state_utf8, p.x, p.y, p.z, o.skater_heading_degrees, at.x, at.y,
             at.z, dt, g->last_frame_dt, g->last_wall_dt, stepped);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 8. body pose, stage A: skeleton probe + one-bone write test (skeleton.cpp holds the engine / memory side)
// ---------------------------------------------------------------------------------------------------------------

struct Q4 {
    float x, y, z, w;
};
Q4 qmul(const Q4& a, const Q4& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
void qrot(const Q4& q, const float v[3], float out[3]) {
    const Q4 p{v[0], v[1], v[2], 0.0f};
    const Q4 r = qmul(qmul(q, p), Q4{-q.x, -q.y, -q.z, q.w});
    out[0] = r.x, out[1] = r.y, out[2] = r.z;
}
Q4 q_of(const float* f) { return {f[0], f[1], f[2], f[3]}; }
float q_angle_deg(const Q4& a, const Q4& b) {  // angle between two rotations
    const float d = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    return 2.0f * std::acos(std::min(1.0f, d)) * kRadToDeg;
}
float dist3(const float a[3], const float b[3]) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

uint64_t entity_model(const vise::NativeHandle& h) {
    vise::NativeCall c;
    c.push_handle(h);
    return nat(nh::GET_ENTITY_MODEL, c, "GET_ENTITY_MODEL") ? c.return_u64(0) : 0;
}
vise::Vec3 ped_bone_coords(const vise::NativeHandle& h, int32_t key, const vise::Vec3& offset) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_i32(key);
    c.push_vec3(offset);
    if (!nat(nh::GET_PED_BONE_COORDS, c, "GET_PED_BONE_COORDS")) return {NAN, NAN, NAN};
    return c.return_vec3(0);
}
int32_t ent_i32_key(uint64_t hash, const vise::NativeHandle& h, int32_t key, const char* what) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_i32(key);
    return nat(hash, c, what) ? c.return_i32(0) : -2;
}
vise::Vec3 bone_world(const vise::NativeHandle& h, int32_t index) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_i32(index);
    if (!nat(nh::GET_WORLD_POSITION_OF_ENTITY_BONE, c, "GET_WORLD_POSITION_OF_ENTITY_BONE")) return {NAN, NAN, NAN};
    return c.return_vec3(0);
}

int find_bone(const std::vector<skel::Bone>& bones, const char* name) {
    for (const auto& b : bones)
        if (_stricmp(b.name, name) == 0) return b.index;
    return -1;
}

std::wstring skate_dir() {
    const std::wstring d = module_dir() + L"\\skate";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

void json_floats(FILE* f, const float* v, int n) {
    std::fputc('[', f);
    for (int i = 0; i < n; ++i) std::fprintf(f, "%s%.7g", i ? "," : "", std::isfinite(v[i]) ? v[i] : 0.0f);
    std::fputc(']', f);
}

void json_name(FILE* f, const char* s) {
    std::fputc('"', f);
    for (; *s; ++s) {
        if (*s == '"' || *s == '\\') std::fputc('\\', f);
        std::fputc(*s, f);
    }
    std::fputc('"', f);
}

// Full dump (ours) + SK8V's skeleton.json (name, tag, parent, bind r/t/s) for the runtime's live_skeleton path.
void write_dumps(uint64_t model, const skel::Pose& p, const std::vector<skel::Bone>& bones) {
    char hex[32];
    std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(model));
    const std::wstring dir = skate_dir();
    const std::wstring path = dir + L"\\skeleton_" + widen(hex) + L".json";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) {
        LOGW("skeleton probe: can't write %s", narrow(path).c_str());
        return;
    }
    std::fprintf(f, "{\n\"model\":\"0x%s\",\"date\":\"2026-12-08\",\"plugin\":\"vise-skate %s\",\n", hex, kVersion);
    std::fprintf(f, "\"layout\":\"pose buffer [K locals][root][K objects][i16 slot[total]][i16 parent[total]]; "
                    "records {quat xyzw, trans xyz_, scale xyz_}; see brain/character/notes/ped-skeleton.md\",\n");
    std::fprintf(f, "\"parts\":%u,\"part0\":%u,\"total\":%u,\"slots\":%u,\"getter_rva\":\"0x%llX\",\n", p.parts,
                 p.part0, p.total, p.slots, static_cast<unsigned long long>(p.getter - p.base));
    std::fprintf(f, "\"bones\":[\n");
    for (size_t i = 0; i < bones.size(); ++i) {
        const skel::Bone& b = bones[i];
        std::fprintf(f, "{\"i\":%d,\"name\":", b.index);
        json_name(f, b.name);
        std::fprintf(f, ",\"id32\":\"0x%08X\",\"id16\":%u,\"part\":%u,\"parent\":%d,\"parent_in_part\":%d,\"slot\":%d,",
                     b.id32, b.id16, b.part, b.parent, b.parent_data, b.slot);
        std::fprintf(f, "\"bind_q\":");
        json_floats(f, b.bq, 4);
        std::fprintf(f, ",\"bind_t\":");
        json_floats(f, b.bt, 3);
        std::fprintf(f, ",\"bind_s\":");
        json_floats(f, b.bs, 3);
        if (b.live) {
            std::fprintf(f, ",\"local\":{\"q\":");
            json_floats(f, b.local.q, 4);
            std::fprintf(f, ",\"t\":");
            json_floats(f, b.local.t, 3);
            std::fprintf(f, ",\"s\":");
            json_floats(f, b.local.s, 3);
            std::fprintf(f, "},\"object\":{\"q\":");
            json_floats(f, b.object.q, 4);
            std::fprintf(f, ",\"t\":");
            json_floats(f, b.object.t, 3);
            std::fprintf(f, ",\"s\":");
            json_floats(f, b.object.s, 3);
            std::fprintf(f, "}");
        }
        std::fprintf(f, "}%s\n", i + 1 < bones.size() ? "," : "");
    }
    std::fprintf(f, "]}\n");
    std::fclose(f);
    // SK8V runtime format (ped.rs PedModel::load / same_skeleton): bones[] {name, tag, parent, r, t, s}.
    const std::wstring sdir = dir + L"\\skeleton_" + widen(hex);
    CreateDirectoryW(sdir.c_str(), nullptr);
    const std::wstring spath = sdir + L"\\skeleton.json";
    FILE* s = nullptr;
    if (_wfopen_s(&s, spath.c_str(), L"wb") != 0) s = nullptr;
    if (s) {
        std::fprintf(s, "{\"bones\":[\n");
        for (size_t i = 0; i < bones.size(); ++i) {
            const skel::Bone& b = bones[i];
            std::fprintf(s, "{\"name\":");
            json_name(s, b.name);
            std::fprintf(s, ",\"tag\":%u,\"parent\":%d,\"r\":", b.id16, b.parent);
            json_floats(s, b.bq, 4);
            std::fprintf(s, ",\"t\":");
            json_floats(s, b.bt, 3);
            std::fprintf(s, ",\"s\":");
            json_floats(s, b.bs, 3);
            std::fprintf(s, "}%s\n", i + 1 < bones.size() ? "," : "");
        }
        std::fprintf(s, "]}\n");
        std::fclose(s);
    }
    LOGI("skeleton probe: wrote %s (%zu bones) and %s", narrow(path).c_str(), bones.size(),
         s ? narrow(spath).c_str() : "(skeleton.json failed)");
}

bool skel_off_logged = false;
void skel_fail(const char* what, const std::string& why) {
    LOGW("%s: %s", what, why.c_str());
    if (skel::status().off && !skel_off_logged) {
        skel_off_logged = true;
        LOGW("skeleton access switched OFF for this session (%s)", skel::last_fault().c_str());
    }
}

void skeleton_probe() {
    const vise::NativeHandle ped = player_ped();
    if (!exists(ped)) return LOGW("skeleton probe: no player ped");
    const uint64_t model = entity_model(ped);
    LOGI("skeleton probe: player ped %016llX:%016llX model 0x%016llX", static_cast<unsigned long long>(ped.lo),
         static_cast<unsigned long long>(ped.hi), static_cast<unsigned long long>(model));
    skel::Pose p;
    std::string why;
    if (!skel::resolve(ped.lo, ped.hi, p, why)) return skel_fail("skeleton probe", why);
    LOGI("skeleton probe: chain CPed %p -> vtable+0xA8 = image+0x%llX%s -> skeleton %p: buffer %p, entity matrix %p, "
         "parts %u (part0 %u bones), total %u bones, slots (K) %u",
         reinterpret_cast<void*>(p.ped), static_cast<unsigned long long>(p.getter - p.base),
         p.getter - p.base == 0x04E258A0 ? " (default getter)" : " (OVERRIDE: not 0x04E258A0)",
         reinterpret_cast<void*>(p.skel), reinterpret_cast<void*>(p.buf), reinterpret_cast<void*>(p.ent), p.parts,
         p.part0, p.total, p.slots);
    std::vector<skel::Bone> bones;
    if (!skel::read_bones(p, bones, why)) return skel_fail("skeleton probe", why);

    // structure checks
    uint32_t named = 0, live = 0, parent_agree = 0, parent_checked = 0, bad_slot = 0, bad_parent = 0;
    std::vector<int> slot_users(p.slots, 0);
    for (const auto& b : bones) {
        if (b.name[0]) ++named;
        if (b.live) ++live;
        if (b.slot >= 0) {
            if (static_cast<uint32_t>(b.slot) >= p.slots) ++bad_slot;
            else ++slot_users[b.slot];
        } else if (b.slot != -1) {
            ++bad_slot;
        }
        if (b.parent < -1 || b.parent >= static_cast<int>(p.total)) ++bad_parent;
        if (b.part == 0 && b.parent_data >= 0) {
            ++parent_checked;
            if (b.parent_data == b.parent) ++parent_agree;
        }
    }
    uint32_t shared_slots = 0;
    for (int u : slot_users) shared_slots += u > 1 ? 1u : 0u;
    LOGI("skeleton probe: %zu bones: %u named, %u animated (slot >= 0, finite records), bad slots %u, shared slots %u, "
         "bad parents %u; part0 parent (bone record +0x46) == pose-table parent for %u of %u",
         bones.size(), named, live, bad_slot, shared_slots, bad_parent, parent_agree, parent_checked);

    // locals compose into objects? object[b] = object[parent] * local[b]
    float worst_pos = 0, worst_ang = 0;
    double sum_pos = 0;
    uint32_t composed = 0;
    for (const auto& b : bones) {
        if (!b.live || b.parent < 0 || !bones[b.parent].live) continue;
        const skel::Bone& pa = bones[b.parent];
        const Q4 pq = q_of(pa.object.q);
        const float st[3] = {b.local.t[0] * pa.object.s[0], b.local.t[1] * pa.object.s[1], b.local.t[2] * pa.object.s[2]};
        float rt[3];
        qrot(pq, st, rt);
        const float pos[3] = {pa.object.t[0] + rt[0], pa.object.t[1] + rt[1], pa.object.t[2] + rt[2]};
        const float e = dist3(pos, b.object.t);
        const float a = q_angle_deg(qmul(pq, q_of(b.local.q)), q_of(b.object.q));
        worst_pos = std::max(worst_pos, e);
        worst_ang = std::max(worst_ang, a);
        sum_pos += e;
        ++composed;
    }
    LOGI("skeleton probe: local->object composition over %u bone pairs: mean %.4f m, worst %.4f m, worst angle %.2f deg "
         "(small = first block is parent-relative locals, second block model-space objects)",
         composed, composed ? sum_pos / composed : 0.0, worst_pos, worst_ang);
    skel::Rec root{};
    if (skel::read_rec(p.root_at(), root))
        LOGI("skeleton probe: root record q (%.3f %.3f %.3f %.3f) t (%.3f %.3f %.3f) s (%.3f %.3f %.3f)", root.q[0],
             root.q[1], root.q[2], root.q[3], root.t[0], root.t[1], root.t[2], root.s[0], root.s[1], root.s[2]);

    // entity matrix vs GET_ENTITY_COORDS
    skel::Entity e{};
    const vise::Vec3 at = coords(ped);
    if (!skel::read_entity(p, e)) return LOGW("skeleton probe: entity matrix unreadable");
    const float atv[3] = {at.x, at.y, at.z};
    LOGI("skeleton probe: entity matrix: X (%.3f %.3f %.3f) Y (%.3f %.3f %.3f) Z (%.3f %.3f %.3f) scale (%.3f %.3f %.3f) "
         "translation %.3f %.3f %.3f + sector (%d, %d) * 32 = (%.3f, %.3f, %.3f); GET_ENTITY_COORDS (%.3f, %.3f, %.3f): "
         "%.4f m apart",
         e.r[0][0], e.r[0][1], e.r[0][2], e.r[1][0], e.r[1][1], e.r[1][2], e.r[2][0], e.r[2][1], e.r[2][2], e.scale[0],
         e.scale[1], e.scale[2], e.t_rem[0], e.t_rem[1], e.t_rem[2], e.sector[0], e.sector[1], e.t_world[0],
         e.t_world[1], e.t_world[2], at.x, at.y, at.z, dist3(e.t_world, atv));

    // known bones against the natives
    const char* names[] = {"SKEL_Head", "SKEL_Neck_1", "SKEL_Spine3", "SKEL_Pelvis", "SKEL_L_Hand", "SKEL_R_Hand",
                           "SKEL_L_Foot", "SKEL_R_Foot"};
    float worst_native = 0;
    int checked = 0;
    for (const char* n : names) {
        const int i = find_bone(bones, n);
        if (i < 0) {
            LOGW("skeleton probe: no bone named %s", n);
            continue;
        }
        const skel::Bone& b = bones[i];
        const vise::Vec3 wa = bone_world(ped, i);
        const vise::Vec3 wb = ped_bone_coords(ped, b.id16, {0, 0, 0});
        const int32_t by16 = ent_i32_key(nh::GET_PED_BONE_INDEX, ped, b.id16, "GET_PED_BONE_INDEX");
        const int32_t by32 = ent_i32_key(nh::GET_ENTITY_BONE_INDEX_BY_NAME, ped, static_cast<int32_t>(b.id32),
                                         "GET_ENTITY_BONE_INDEX_BY_NAME");
        const float a3[3] = {wa.x, wa.y, wa.z}, b3[3] = {wb.x, wb.y, wb.z};
        float ours[3] = {NAN, NAN, NAN};
        if (b.live) skel::to_world(e, b.object.t, ours);
        const float ea = b.live ? dist3(ours, a3) : NAN, eb = b.live ? dist3(ours, b3) : NAN;
        if (b.live && std::isfinite(ea)) worst_native = std::max(worst_native, ea), ++checked;
        LOGI("skeleton probe: %-12s idx %3d id16 %5u id32 %08X slot %4d parent %3d | ours (%.3f, %.3f, %.3f) | "
             "GET_WORLD_POSITION_OF_ENTITY_BONE(idx) (%.3f, %.3f, %.3f) err %.4f m | GET_PED_BONE_COORDS(id16) "
             "(%.3f, %.3f, %.3f) err %.4f m | GET_PED_BONE_INDEX(id16) %d, GET_ENTITY_BONE_INDEX_BY_NAME(id32) %d",
             n, i, b.id16, b.id32, b.slot, b.parent, ours[0], ours[1], ours[2], wa.x, wa.y, wa.z, ea, wb.x, wb.y, wb.z, eb,
             by16, by32);
    }
    LOGI("skeleton probe: RESULT chain %s: %d bones checked, worst error vs GET_WORLD_POSITION_OF_ENTITY_BONE %.4f m",
         checked > 0 && worst_native < 0.02f ? "VALID" : "NOT VALIDATED", checked, worst_native);
    write_dumps(model, p, bones);
}

// ---- one-bone write test ----------------------------------------------------------------------------------------

struct PoseTest {
    bool on = false;
    vise::NativeHandle ped{};
    int bone = -1, slot = -1;
    int32_t id16 = 0;
    uintptr_t skel = 0, buf = 0, obj_at = 0, loc_at = 0;
    bool do_obj = true, do_loc = true;
    skel::Rec orig_obj{}, orig_loc{};
    float w_obj[4] = {}, w_loc[4] = {};
    Q4 delta{};
    vise::Vec3 tip0{};  // GET_PED_BONE_COORDS(bone, offset) before the write
    ULONGLONG t0 = 0, rewrite_at = 0, end_at = 0, next_log = 0;
    uint32_t ticks = 0, kept_obj = 0, lost_obj = 0, kept_loc = 0, lost_loc = 0, rewrites = 0, moves = 0;
    uint32_t p2_kept = 0, p2_lost = 0;  // phase 2: object record still ours at the next tick / game's again
    bool held_by_us = false, timing_pending = false;
};
PoseTest g_pt;
constexpr vise::Vec3 kTipOffset{0.0f, 0.3f, 0.0f};  // 30 cm along the bone's Y: moves when the bone rotates

bool same4(const float* a, const float* b) { return std::memcmp(a, b, 16) == 0; }

void pose_test_start() {
    PoseTest& t = g_pt;
    if (!g->cfg.pose_test) return LOGW("pose write test: disabled in ini (pose_test=0)");
    if (t.on) return LOGI("pose write test: already running");
    if (g->skate != SkateState::off) return LOGW("pose write test: not while skating");
    const vise::NativeHandle ped = player_ped();
    if (const char* why = blocked(ped)) return LOGW("pose write test refused: %s", why);
    skel::Pose p;
    std::string why;
    if (!skel::resolve(ped.lo, ped.hi, p, why)) return skel_fail("pose write test", why);
    std::vector<skel::Bone> bones;
    if (!skel::read_bones(p, bones, why)) return skel_fail("pose write test", why);
    int i = find_bone(bones, g->cfg.pose_test_bone.c_str());
    if (i < 0 || bones[i].slot < 0) i = find_bone(bones, "SKEL_Neck_1");
    if (i < 0 || bones[i].slot < 0 || !bones[i].live)
        return LOGW("pose write test: bone %s (or SKEL_Neck_1) not found or not animated", g->cfg.pose_test_bone.c_str());
    t = PoseTest{};
    t.ped = ped;
    t.bone = i;
    t.slot = bones[i].slot;
    t.id16 = bones[i].id16;
    t.skel = p.skel;
    t.buf = p.buf;
    t.obj_at = p.object_at(t.slot);
    t.loc_at = p.local_at(t.slot);
    t.do_obj = g->cfg.pose_test_block != "local";
    t.do_loc = g->cfg.pose_test_block != "object";
    if (!skel::read_rec(t.obj_at, t.orig_obj) || !skel::read_rec(t.loc_at, t.orig_loc))
        return LOGW("pose write test: records unreadable");
    const float h = g->cfg.pose_test_degrees * kDegToRad * 0.5f;
    t.delta = {std::sin(h), 0.0f, 0.0f, std::cos(h)};  // about the bone's own X axis
    if (!g->hold.held) t.held_by_us = hold_player(false);
    t.tip0 = ped_bone_coords(ped, t.id16, kTipOffset);
    const Q4 no = qmul(q_of(t.orig_obj.q), t.delta), nl = qmul(q_of(t.orig_loc.q), t.delta);
    const float wo[4] = {no.x, no.y, no.z, no.w}, wl[4] = {nl.x, nl.y, nl.z, nl.w};
    std::memcpy(t.w_obj, wo, 16);
    std::memcpy(t.w_loc, wl, 16);
    bool ok = true;
    if (t.do_obj) ok = skel::write_quat(t.obj_at, t.w_obj) && ok;
    if (t.do_loc) ok = skel::write_quat(t.loc_at, t.w_loc) && ok;
    if (!ok) {
        skel_fail("pose write test: write failed", skel::status().why);
        if (t.held_by_us) release_player("pose test failed");
        return;
    }
    const vise::Vec3 tip1 = ped_bone_coords(ped, t.id16, kTipOffset);
    const float a[3] = {t.tip0.x, t.tip0.y, t.tip0.z}, b[3] = {tip1.x, tip1.y, tip1.z};
    t.on = true;
    t.t0 = GetTickCount64();
    t.rewrite_at = t.t0 + 1000;
    t.end_at = t.t0 + static_cast<ULONGLONG>(g->cfg.pose_test_seconds * 1000.0f);
    t.timing_pending = true;
    skel::buf_reset();
    skel::buf_note(t.buf);
    skel::timing_start(t.obj_at, t.w_obj, static_cast<uint32_t>(g->cfg.pose_test_seconds * 1000.0f));
    LOGI("pose write test: bone %s idx %d slot %d id16 %d, %+.0f deg about its X, block %s; object record %p, local "
         "record %p; written once now (phase 1: 1 s watch), then re-written every tick (phase 2) until %.0f s. Bone tip "
         "(GET_PED_BONE_COORDS offset 0,0.3,0) moved %.3f m right after the write (same tick)",
         bones[i].name, i, t.slot, t.id16, g->cfg.pose_test_degrees, g->cfg.pose_test_block.c_str(),
         reinterpret_cast<void*>(t.obj_at), reinterpret_cast<void*>(t.loc_at), g->cfg.pose_test_seconds, dist3(a, b));
}

void pose_test_finish(const char* why) {
    PoseTest& t = g_pt;
    t.on = false;
    skel::Rec o{}, l{};
    const bool ro = skel::read_rec(t.obj_at, o), rl = skel::read_rec(t.loc_at, l);
    int restored = 0;  // only where our value is still in place (else the game owns the record again)
    if (ro && t.do_obj && same4(o.q, t.w_obj) && skel::write_quat(t.obj_at, t.orig_obj.q)) ++restored;
    if (rl && t.do_loc && same4(l.q, t.w_loc) && skel::write_quat(t.loc_at, t.orig_loc.q)) ++restored;
    LOGI("pose write test: end (%s) after %u ticks: object record kept our value on %u ticks, game-overwritten on %u; "
         "local record kept %u, overwritten %u; %u re-writes; %d records restored (still ours at the end)",
         why, t.ticks, t.kept_obj, t.lost_obj, t.kept_loc, t.lost_loc, t.rewrites, restored);
    LOGI("pose write test: phase 2 (re-written every tick): object record still ours at the next tick on %u ticks, "
         "the game's again on %u; %u buffer moves followed. Visible on screen only if the user saw the head turn",
         t.p2_kept, t.p2_lost, t.moves);
    LOGI("pose write test: buffers: %s", skel::buf_summary().c_str());
    LOGI("pose write test: VERDICT %s",
         t.lost_obj + t.lost_loc == 0       ? "tick-time writes STICK (nothing rewrote the records between ticks)"
         : t.kept_obj + t.kept_loc == 0     ? "the game rewrites the records every frame: a post-anim hook is REQUIRED"
                                            : "mixed: the game rewrites some ticks (see the per-tick lines)");
    if (t.held_by_us) release_player("pose test end");
}

void pose_test_tick() {
    PoseTest& t = g_pt;
    if (t.timing_pending && !t.on && skel::timing_done()) {
        t.timing_pending = false;
        LOGI("pose write test: change timing of the object record (watcher thread): %s", skel::timing_summary().c_str());
    }
    if (!t.on) return;
    const ULONGLONG now = GetTickCount64();
    ++t.ticks;
    const vise::NativeHandle ped = player_ped();
    if (!same(ped, t.ped)) return pose_test_finish("player ped changed");
    skel::Pose p;
    std::string why;
    if (!skel::resolve(ped.lo, ped.hi, p, why)) {
        skel_fail("pose write test", why);
        return pose_test_finish("skeleton lost");
    }
    if (p.skel != t.skel || p.buf != t.buf) {
        // The buffer moves every 0.3-0.5 s (2026-12-08): follow it. The new buffer holds the game's pose, so phase 1
        // counts it as overwritten; phase 2 writes into the new records from this tick on.
        ++t.moves;
        LOGI("pose write test: tick %u: skeleton %p -> %p, buffer %p -> %p (move %u); following: object record %p, "
             "local record %p",
             t.ticks, reinterpret_cast<void*>(t.skel), reinterpret_cast<void*>(p.skel), reinterpret_cast<void*>(t.buf),
             reinterpret_cast<void*>(p.buf), t.moves, reinterpret_cast<void*>(p.object_at(t.slot)),
             reinterpret_cast<void*>(p.local_at(t.slot)));
        t.skel = p.skel;
        t.buf = p.buf;
        t.obj_at = p.object_at(t.slot);
        t.loc_at = p.local_at(t.slot);
        skel::timing_retarget(t.obj_at);
    }
    skel::buf_note(p.buf);
    skel::Rec o{}, l{};
    if (!skel::read_rec(t.obj_at, o) || !skel::read_rec(t.loc_at, l)) return pose_test_finish("records unreadable");
    const bool ko = t.do_obj && same4(o.q, t.w_obj), kl = t.do_loc && same4(l.q, t.w_loc);
    const bool phase2 = now >= t.rewrite_at;
    if (t.do_obj) (ko ? t.kept_obj : t.lost_obj)++;
    if (t.do_loc) (kl ? t.kept_loc : t.lost_loc)++;
    if (phase2 && t.do_obj) (ko ? t.p2_kept : t.p2_lost)++;
    const vise::Vec3 tip = ped_bone_coords(ped, t.id16, kTipOffset);
    const float a[3] = {t.tip0.x, t.tip0.y, t.tip0.z}, b[3] = {tip.x, tip.y, tip.z};
    if (t.ticks <= 12 || now >= t.next_log) {
        t.next_log = now + 500;
        LOGI("pose write test: tick %u (+%llu ms, phase %d): object %s (angle to ours %.1f deg), local %s (%.1f deg); "
             "bone tip %.3f m from before the test",
             t.ticks, now - t.t0, phase2 ? 2 : 1, !t.do_obj ? "-" : ko ? "KEPT" : "OVERWRITTEN",
             q_angle_deg(q_of(o.q), q_of(t.w_obj)), !t.do_loc ? "-" : kl ? "KEPT" : "OVERWRITTEN",
             q_angle_deg(q_of(l.q), q_of(t.w_loc)), dist3(a, b));
    }
    if (now >= t.end_at) return pose_test_finish("time");
    if (!phase2) return;
    // phase 2: the game's current value (or ours) rotated by the delta, every tick
    bool ok = true, wrote = false;
    if (t.do_obj && !ko) {
        wrote = true;
        const Q4 n = qmul(q_of(o.q), t.delta);
        const float w[4] = {n.x, n.y, n.z, n.w};
        std::memcpy(t.w_obj, w, 16);
        skel::timing_set_ours(t.w_obj);
        ok = skel::write_quat(t.obj_at, t.w_obj) && ok;
    }
    if (t.do_loc && !kl) {
        wrote = true;
        const Q4 n = qmul(q_of(l.q), t.delta);
        const float w[4] = {n.x, n.y, n.z, n.w};
        std::memcpy(t.w_loc, w, 16);
        ok = skel::write_quat(t.loc_at, t.w_loc) && ok;
    }
    if (wrote) ++t.rewrites;
    if (!ok) {
        skel_fail("pose write test: write failed", skel::status().why);
        pose_test_finish("write fault");
    }
}

// ---- find pose writer (hardware write watch; the work is in skeleton.cpp) ---------------------------------------

struct WatchRun {
    vise::NativeHandle ped{};
};
WatchRun g_wr;

void watch_start_req() {
    if (g_pt.on) return LOGW("pose writer watch: not while the pose write test runs (its writes would hit the watch)");
    if (skel::watch_active()) return LOGI("pose writer watch: already running");
    const vise::NativeHandle ped = player_ped();
    if (const char* why = blocked(ped)) return LOGW("pose writer watch refused: %s", why);
    skel::Pose p;
    std::string why;
    if (!skel::resolve(ped.lo, ped.hi, p, why)) return skel_fail("pose writer watch", why);
    std::vector<skel::Bone> bones;
    if (!skel::read_bones(p, bones, why)) return skel_fail("pose writer watch", why);
    const int i = find_bone(bones, g->cfg.pose_test_bone.c_str());
    if (i < 0 || bones[i].slot < 0 || !bones[i].live)
        return LOGW("pose writer watch: bone %s not found or not animated", g->cfg.pose_test_bone.c_str());
    g_wr.ped = ped;
    std::string msg;
    if (!skel::watch_start(p, bones[i].slot, static_cast<uint32_t>(g->cfg.watch_hits),
                           static_cast<uint32_t>(g->cfg.watch_ms), msg))
        return LOGW("pose writer watch: not started: %s", msg.c_str());
    LOGI("pose writer watch: bone %s slot %d: %s", bones[i].name, bones[i].slot, msg.c_str());
}

void watch_tick() {
    if (!skel::watch_active()) return;
    std::vector<std::string> lines;
    const vise::NativeHandle ped = player_ped();
    skel::Pose p;
    std::string why;
    const bool ok = same(ped, g_wr.ped) && skel::resolve(ped.lo, ped.hi, p, why);
    skel::watch_tick(ok ? &p : nullptr, lines);
    for (const std::string& l : lines) LOGI("%s", l.c_str());
}
// ---------------------------------------------------------------------------------------------------------------
// 7. menu
// ---------------------------------------------------------------------------------------------------------------

std::string status_line() {
    Runtime& r = g->run;
    char rs[96];
    if (!r.mod || !r.error.empty()) std::snprintf(rs, sizeof(rs), "runtime: NOT LOADED");
    else if (r.faulted) std::snprintf(rs, sizeof(rs), "runtime: FAULTED");
    else if (!r.rt) std::snprintf(rs, sizeof(rs), "LAYER MODE (ABI %u)", r.abi);
    else {
        SvOutput o{};
        rt_output(o);
        std::snprintf(rs, sizeof(rs), "runtime %s", status_name(o.status));
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s | pad %s%s | ground %s%u tris | %s", rs, g->pad.source,
                  g->pad.last.connected ? "" : " (none)",
                  g->smp.st == SampleState::probing ? "sampling... " : "", g->smp.last_tris,
                  g->skate == SkateState::active ? "SKATING"
                  : g->skate == SkateState::activating ? "activating"
                  : g->hold.held ? "HELD"
                                 : "free");
    return buf;
}

void log_status() {
    LOGI("status: %s", status_line().c_str());
    Runtime& r = g->run;
    LOGI("status: dll %s abi %u error '%s' rt %p faulted %d | sampler g%u ok %u failed %u tris %u skipped cells %u "
         "| controls %zu | camera %d | ticks %llu | dt frame %.4f wall %.4f",
         narrow(g->cfg.runtime_dll).c_str(), r.abi, r.error.c_str(), r.rt, r.faulted ? 1 : 0, g->smp.generation,
         g->smp.last_ok, g->smp.last_fail, g->smp.last_tris, g->smp.last_skipped_cells, g->cfg.controls.size(),
         g->cfg.camera ? 1 : 0, static_cast<unsigned long long>(g->ticks), g->last_frame_dt, g->last_wall_dt);
    if (r.live()) LOGI("status: runtime says '%s'", rt_status_text().c_str());
}

// ---------------------------------------------------------------------------------------------------------------
// 0.8.0 (2026-12-08, PORT.md section 21): debug toggles, collision debug view, perf profile
// ---------------------------------------------------------------------------------------------------------------

std::atomic<bool> g_fine_probes{true}, g_rt_verbose{false};
int g_rt_verbose_sent = -1;  // last value sent to the runtime (-1 = none)

void VISE_CALL on_perf_toggle(void*, int32_t on) { perf::set_enabled(on != 0); }
void VISE_CALL on_legend_window_toggle(void*, int32_t on) { hud_overlay::set_window_allowed(on != 0); }
void VISE_CALL on_walls_rays_toggle(void*, int32_t on) { walls::set_rays(on != 0); }
void VISE_CALL on_fine_probes_toggle(void*, int32_t on) { g_fine_probes.store(on != 0); }
void VISE_CALL on_rails_toggle(void*, int32_t on) { rails::set_enabled(on != 0); }
void VISE_CALL on_dynamic_toggle(void*, int32_t on) { dynamic::set_enabled(on != 0); }
void VISE_CALL on_ped_parts_toggle(void*, int32_t on) { dynamic::set_ped_parts(on != 0); }  // 2026-12-09 dynbounds
void VISE_CALL on_rt_verbose_toggle(void*, int32_t on) { g_rt_verbose.store(on != 0); }
void VISE_CALL on_view_toggle(void*, int32_t on) { g_view_on.store(on != 0); }
void VISE_CALL on_bake_toggle(void*, int32_t on) { bake::set_enabled(on != 0); }

void rt_verbose_tick() {
    Runtime& r = g->run;
    if (!r.live()) return;
    const int want = g_rt_verbose.load() ? 1 : 0;
    if (want == g_rt_verbose_sent) return;
    g_rt_verbose_sent = want;
    auto fn = reinterpret_cast<SvSetVerboseLogFn>(GetProcAddress(r.mod, "sv_set_verbose_log"));
    if (!fn) return LOGW("runtime verbose log: no sv_set_verbose_log export");
    uint32_t ret = 0;
    auto f = [&] { ret = fn(r.rt, static_cast<uint32_t>(want)); };
    if (!guarded(f)) return runtime_fault("sv_set_verbose_log");
    LOGI("runtime verbose log %s (sv_set_verbose_log -> %u)", want ? "ON" : "off", ret);
}

// 2026-12-09 (user): Debug "Skater body" / "Board deck" collision -> sv_set_world_collision (optional)
// 2026-12-10 (user): the skating or walking value per diagcoll::riding_state; sent only when the mask changes
void world_coll_tick() {
    static uint32_t sent = 3;  // the runtime's default (retail): nothing to send until the mask changes
    Runtime& r = g->run;
    const uint32_t state = g->life_have ? g->life.skate_state : 0;
    const uint32_t want = diagcoll::world_mask(diagcoll::mode_of(state));
    if (!r.live() || want == sent) return;
    sent = want;
    auto fn = reinterpret_cast<SvSetWorldCollisionFn>(GetProcAddress(r.mod, "sv_set_world_collision"));
    if (!fn) return LOGW("world collision switches: no sv_set_world_collision export (older runtime)");
    uint32_t ret = 0;
    auto f = [&] { ret = fn(r.rt, want); };
    if (!guarded(f)) return runtime_fault("sv_set_world_collision");
    LOGI("Skate world collision: skater body %s (%s, Skate state %s %u), board deck/trucks %s "
         "(sv_set_world_collision(%u) readback %u%s)",
         want & 1 ? "on" : want & 4 ? "cars only" : "off", diagcoll::mode_name(diagcoll::mode_of(state)),
         skate_state_name(state), state, want & 2 ? "on" : "off", want, ret,
         ret != want ? ", MISMATCH: older runtime drops bit 2 (body off the world, cars too)" : "");
}


// 2026-12-10 (user): Skate 3 camera Low / High (camera::g_type) -> sv_set_camera_type when it changes
void cam_type_tick() {
    Runtime& r = g->run;
    const int want = camera::g_type.load();
    if (!r.live() || want == r.camera_sent) return;
    r.camera_sent = want;
    auto fn = reinterpret_cast<SvSetCameraTypeFn>(GetProcAddress(r.mod, "sv_set_camera_type"));
    if (!fn) return LOGW("camera type: no sv_set_camera_type export (older runtime)");
    uint32_t ret = 0;
    auto f = [&] { ret = fn(r.rt, static_cast<uint32_t>(want)); };
    if (!guarded(f)) return runtime_fault("sv_set_camera_type");
    LOGI("Skate camera: %s (sv_set_camera_type(%d) -> %u)", want ? "High" : "Low", want, ret);
}

// 2026-12-10 (user): regular / goofy (camera::g_goofy, LB + R3) -> sv_set_stance when it changes
void stance_tick() {
    static int sent = -1;
    Runtime& r = g->run;
    const int want = camera::g_goofy.load();
    if (!r.live()) return;
    if(sent<0) sent=static_cast<int>((g->cfg.presentation_flags>>3)&1);
    if (want == sent) return;
    auto fn = reinterpret_cast<SvSetStanceFn>(GetProcAddress(r.mod, "sv_set_stance"));
    if (!fn) return LOGW("stance: no sv_set_stance export (older runtime)");
    uint32_t ret = 0;
    auto f = [&] { ret = fn(r.rt, static_cast<uint32_t>(want)); };
    if (!guarded(f)) return runtime_fault("sv_set_stance");
    if(ret) sent=want;
    LOGI("Skate stance: %s (sv_set_stance(%d) -> %u)", want ? "goofy" : "regular", want, ret);
}

// 2026-12-10 (user): gun mode (LB + B on the main card page). While riding with a weapon in hand: LT held = aim
// (GTA's gameplay camera, right stick turns it), LT + RT = fire script bullets toward the screen centre. LT never
// reaches Skate in gun mode; RT and the right stick don't while aiming. Brain: world/skate/notes/
// 2026-12-10-shooting-while-skating.md (step 1: the Skate pose is untouched, no ammo used).
namespace gun {
constexpr uint64_t HELD_WEAPON = 0xA8FED2547BDA3A0Full;    // _GET_PED_CURRENT_HELD_WEAPON h -> u32 [vrf]
constexpr uint64_t WEAPON_ENTITY = 0x650F4A03C4C6F56Cull;  // GET_CURRENT_PED_WEAPON_ENTITY_INDEX h, i32 -> h [vrf]
constexpr uint64_t SHOOT_BULLET = 0x389F90D37989AB34ull;   // SHOOT_SINGLE_BULLET_BETWEEN_COORDS [vrf, scr]
constexpr uint64_t CAM_COORD = 0x13D4BE90ACAD1FDAull, CAM_ROT = 0x7A22D9359FD97A42ull;  // GET_FINAL_RENDERED_CAM_*
constexpr uint64_t MAX_AMMO_IN_CLIP = 0x15769D055C723003ull;  // GET_MAX_AMMO_IN_CLIP h, u32 -> i32 [vrf]
constexpr uint32_t kUnarmed = 0x5595784Fu;  // the scripts' unarmed literal
constexpr int kRightHand = 22798;                             // SKEL_R_Hand id16 (board.cpp)
constexpr uint64_t SHOOT_TRIGGER = 0xEAAB194FB3A80D82ull;  // PED::_SHOOT_TRIGGER_AT_COORDS h, v3, b, f32, i32, f32 -> h [dis, scr]
constexpr uint64_t FORCED_AIM = 0x514D02F02A033E99ull;  // PLAYER::SET_PLAYER_FORCED_AIM i32, b, h, i32, b, b [corroborated]
constexpr uint64_t IS_PED_AIMING = 0x4A3021953243129Dull;     // PED::_IS_PED_AIMING h -> b [scr]
constexpr uint64_t PED_FORCE_AIM = 0x5B0D5C1759968CEC;  // PED::_SET_PED_FORCE_AIM h, b (RE note 3c: bit 9 at +0x174)
bool aiming = false;
uint32_t weapon = 0;
ULONGLONG next_shot = 0;
uint32_t shots = 0;
// 2026-12-10 (user): B reloads. Our own magazine (the weapon's clip size); the ped's real ammo is never touched
// (no hash-based clip natives in 1.0.2.1; SET_AMMO_IN_CLIP takes a GUID: a hash crashes).
uint32_t clip_weapon = 0;
int clip = 0, clip_max = 0;
ULONGLONG reload_until = 0;
bool aim_started = false;  // set when an aim starts (the camera drift check resets)
constexpr uint64_t GAMEPLAY_CAM_COORD = 0xF467A691A6ACDFDFull;  // CAMERA::GET_GAMEPLAY_CAM_COORD -> v3 [name]
bool reloading() { return reload_until && GetTickCount64() < reload_until; }

void load_clip(const vise::NativeHandle& ped) {
    if (weapon == clip_weapon) return;
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_u32(weapon);
    const int n = nat(MAX_AMMO_IN_CLIP, c, "GET_MAX_AMMO_IN_CLIP") ? c.return_i32(0) : 0;
    clip_max = n > 0 && n < 1000 ? n : 12;
    clip = clip_max;
    clip_weapon = weapon;
    LOGI("gun: weapon 0x%08X, clip %d (GET_MAX_AMMO_IN_CLIP -> %d)", weapon, clip_max, n);
}

void set_aim(bool on, const char* why) {
    if (aiming == on) return;
    aiming = on;
    aim_started = on;
    {  // 2026-12-10 experiments (RE note 3c): GTA actions enabled this aim? (gun_free_controls 2 = every other aim)
        static uint32_t aims = 0;
        const int m = g->cfg.gun_free_controls;
        g_gun_free.store(on && (m == 1 || (m == 2 && (aims++ & 1))));
        ainj::set_aim_hold(on && g->cfg.gun_matrix_place);
        if (on) LOGI("gun: this aim: GTA actions %s, _SET_PED_FORCE_AIM %s, ped moved by %s", g_gun_free.load() ? "ALL ENABLED" : "disabled (skate set)",
                     g->cfg.gun_force_aim ? "every tick" : "off", g->cfg.gun_matrix_place ? "its matrix (no teleport natives)" : "the teleport natives");
        if (!on && g->cfg.gun_force_aim) {
            vise::NativeCall c;
            c.push_handle(player_ped());
            c.push_bool(false);
            nat(PED_FORCE_AIM, c, "_SET_PED_FORCE_AIM");
        }
    }
    camera::g_gta_aiming.store(false);
    camera::g_yield.store(on);
    controls::set_look_passthrough(on);
    // 2026-12-10 (user) experiment (SK8V's split): GTA's upper body on Skate's hips and spine, and GTA told to aim
    // with SET_PLAYER_FORCED_AIM(player 0, on, no target, -1, 0, 0), the scripts' own call [scr, 28 calls]
    if (g->cfg.gun_upper_gta) {
        pose::set_spine_full(g->cfg.gun_spine_full);
        pose::set_upper_gta(on);
        vise::NativeCall c;
        c.push_i32(0);  // GET_PLAYER_INDEX() is the constant 0 in story mode [vrf]
        c.push_bool(on);
        c.push_handle(vise::NativeHandle{});
        c.push_i32(-1);
        c.push_bool(false);
        c.push_bool(false);
        nat(FORCED_AIM, c, "SET_PLAYER_FORCED_AIM");
    }
    LOGI("gun: aim %s (%s, weapon 0x%08X, %u shots so far)", on ? "ON" : "off", why, weapon, shots);
}

// 2026-12-10 (user: a 360 while aiming twists and glitches the body): GTA's aim pose is built relative to the ped root,
// which faced the board, so the chest had to twist up to 180 deg (and flip side at 180). While aiming the root turns
// toward the camera yaw, at most gun_face_max_deg from the board, rate-limited; past the limit it keeps the side it is
// on (no jump at 180). Returns the offset added to the board heading (radians), 0 when not aiming.
float face_aim(float board_hdg, float dt) {
    static float off = 0.0f;
    static ULONGLONG t_aim = 0;  // first tick of this aim (0 = not aiming)
    const float max = g->cfg.gun_face_max_deg * kDegToRad;
    if (!aiming) {
        pose::set_aim_look(false, 0.0f, 0.0f);
        pose::set_one_arm(false);
        t_aim = 0;
        return off = 0.0f;
    }
    if (!t_aim) t_aim = GetTickCount64();
    vise::NativeCall cr;
    cr.push_i32(2);
    if (!nat(CAM_ROT, cr, "GET_FINAL_RENDERED_CAM_ROT")) return off;
    vise::Vec3 rot = cr.return_vec3(0);  // radians: x pitch, z yaw
    // 2026-12-10 (user: the first aim snapped behind-left; trace): until GTA's aim camera has taken over (~300 ms:
    // waits for GTA's aim, then a 200 ms ease) GTA's gameplay camera follows the ped's heading, so turning the ped
    // swung the camera with it and the two chased each other to the turn limit. Hold the turn until camera.cpp has
    // handed the view to GTA and its ease is over (camera::g_gta_cam_at).
    {
        const ULONGLONG at = camera::g_gta_cam_at.load(), now = GetTickCount64();
        if ((at == 0 || now < at) && now - t_aim < 1500) return off = 0.0f;  // 1.5 s cap: no skate camera to hand off
    }
    if (max > 0.0f && g->cfg.gun_matrix_place) {
        const float rel = wrap_pi(rot.z - board_hdg);  // camera yaw and ped heading share the convention
        const float target = std::fabs(rel) <= max ? rel : (off >= 0.0f ? max : -max);
        const float step = g->cfg.gun_face_rate_dps * kDegToRad * std::clamp(dt, 0.0f, 0.1f);
        off += std::clamp(target - off, -step, step);
        // 2026-12-10 diag (user: the first aim swings ~135 deg left, later aims don't): per tick for the aim's first
        // 1.5 s: does GTA's camera follow the ped's turn (camera relative to the ped constant = feedback loop)?
        if (GetTickCount64() - t_aim < 1500) {
            vise::NativeCall rh;
            const float relh = nat(0xFB7667553B540AC9ull, rh, "GET_GAMEPLAY_CAM_RELATIVE_HEADING") ? rh.return_f32(0) : NAN;
            LOGI("gun aim trace +%llu ms: camera %.1f (%s), cam rel to ped %.1f, ped now %.1f, board %.1f, turn %.1f -> "
                 "target %.1f deg",
                 static_cast<unsigned long long>(GetTickCount64() - t_aim), rot.z * kRadToDeg,
                 GetTickCount64() - t_aim < 300 ? "skate view" : "GTA", relh * kRadToDeg,
                 heading_rad(player_ped()) * kRadToDeg, board_hdg * kRadToDeg, off * kRadToDeg, target * kRadToDeg);
        }
    } else {
        off = 0.0f;
    }
    // 2026-12-10 (user: the head did not match the aim): neck / head turn toward the camera ray, relative to the root
    pose::set_aim_look(g->cfg.gun_head_look && g->cfg.gun_upper_gta, wrap_pi(rot.z - (board_hdg + off)), rot.x);
    // 2026-12-10 (user): aiming behind the board: one arm (the left arm stays Skate's); 15 deg hysteresis
    static bool one = false;
    const float behind = std::fabs(wrap_pi(rot.z - board_hdg)) * 180.0f / kPi;
    const float lim = g->cfg.gun_one_arm_deg;
    const bool now_one = lim > 0.0f && (one ? behind > lim - 15.0f : behind > lim);
    if (now_one != one) LOGI("gun: %s-arm aim (aim %.0f deg from the board)", now_one ? "one" : "two", behind);
    one = now_one;
    pose::set_one_arm(one);
    return off;
}

void fire(const vise::NativeHandle& ped) {
    vise::NativeCall cc, cr;
    cr.push_i32(2);
    if (!nat(CAM_COORD, cc, "GET_FINAL_RENDERED_CAM_COORD") || !nat(CAM_ROT, cr, "GET_FINAL_RENDERED_CAM_ROT")) return;
    const vise::Vec3 cp = cc.return_vec3(0), rot = cr.return_vec3(0);  // rot radians: x pitch, z yaw
    const float dx = -std::sin(rot.z) * std::cos(rot.x), dy = std::cos(rot.z) * std::cos(rot.x), dz = std::sin(rot.x);
    // 2026-12-10 (user): the bullet lands where the crosshair is: the camera-centre ray's hit (else 300 m down it), and
    // starts at the drawn (Skate-posed) right hand, not the body.
    vise::Vec3 to{cp.x + dx * 300.0f, cp.y + dy * 300.0f, cp.z + dz * 300.0f};
    const bool hit = aimmark::centre_hit(ped, to);
    // 2026-12-10 RE (brain world/skate/notes/2026-12-10-native-shooting-re.md): _SHOOT_TRIGGER_AT_COORDS fires the gun
    // in the ped's hand from its muzzle through CWeapon::Fire (ammo, flash, sound); only the direction comes from `to`.
    // Layout as the scripts call it: (ped, coord, 1, -1.0f, attach point 0 = primary hand, -1.0f). ini gun_native_fire=0:
    // the script bullet below instead (only it needs the start point, review D11).
    if (g->cfg.gun_native_fire) {
        vise::NativeCall t;
        t.push_handle(ped);
        t.push_vec3(to);
        t.push_bool(true);
        t.push_f32(-1.0f);
        t.push_i32(0);
        t.push_f32(-1.0f);
        if (nat(SHOOT_TRIGGER, t, "_SHOOT_TRIGGER_AT_COORDS")) {
            if (++shots <= 3 || shots % 50 == 0)
                LOGI("gun: shot #%u: the gun's muzzle (_SHOOT_TRIGGER_AT_COORDS) to %s (%.1f, %.1f, %.1f), weapon 0x%08X",
                     shots, hit ? "the crosshair hit" : "300 m out", to.x, to.y, to.z, weapon);
            return;
        }
    }
    vise::Vec3 from{NAN, NAN, NAN};
    // 2026-12-10: _GET_LAST_DRAWN_POSITION_OF_ENTITY_BONE gave (-0.2, -0.3, -0.2) (not world space): every shot came
    // from near the map origin. GET_PED_BONE_COORDS (world), kept only within 3 m of the ped.
    const char* src = "right hand";
    {
        const vise::Vec3 pp = coords(ped);
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_i32(kRightHand);
        c.push_vec3({0.0f, 0.0f, 0.0f});
        if (nat(nh::GET_PED_BONE_COORDS, c, "GET_PED_BONE_COORDS")) {
            const vise::Vec3 h = c.return_vec3(0);
            const float d2 = (h.x - pp.x) * (h.x - pp.x) + (h.y - pp.y) * (h.y - pp.y) + (h.z - pp.z) * (h.z - pp.z);
            if (std::isfinite(d2) && d2 < 9.0f) from = h;
        }
    }
    if (!std::isfinite(from.x + from.y + from.z)) {
        src = "weapon entity";
        vise::NativeCall we;
        we.push_handle(ped);
        we.push_i32(0);
        if (nat(WEAPON_ENTITY, we, "GET_CURRENT_PED_WEAPON_ENTITY_INDEX") && we.return_handle(0).valid())
            from = coords(we.return_handle(0));
    }
    if (!std::isfinite(from.x + from.y + from.z)) {
        src = "ped + 1.3 m";
        from = coords(ped);
        from.z += 1.3f;
    }
    {  // start 0.3 m toward the target: no self-hit
        const float ux = to.x - from.x, uy = to.y - from.y, uz = to.z - from.z;
        const float len = std::sqrt(ux * ux + uy * uy + uz * uz);
        if (len > 0.5f) from = {from.x + ux / len * 0.3f, from.y + uy / len * 0.3f, from.z + uz / len * 0.3f};
    }
    vise::NativeCall c;
    c.push_vec3(from);
    c.push_vec3(to);
    c.push_i32(g->cfg.gun_damage);
    c.push_bool(true);  // perfect accuracy
    c.push_u32(weapon);
    c.push_handle(ped);
    c.push_bool(true);  // audible
    c.push_f32(-1.0f);  // default bullet speed
    c.push_bool(true);
    if (!nat(SHOOT_BULLET, c, "SHOOT_SINGLE_BULLET_BETWEEN_COORDS")) return;
    if (++shots <= 3 || shots % 50 == 0)
        LOGI("gun: shot #%u from %s (%.2f, %.2f, %.2f) to %s (%.1f, %.1f, %.1f), weapon 0x%08X, damage %d", shots, src, from.x,
             from.y, from.z, hit ? "the crosshair hit" : "300 m out", to.x, to.y, to.z, weapon, g->cfg.gun_damage);
}

// 2026-12-10 (user): GTA's own weapon reticle while aiming. Forcing INPUT_AIM each tick with
// SET_CONTROL_VALUE_NEXT_FRAME (as the game's scripts do), with INPUT_AIM left out of the suppressed set, showed the
// reticle in game; GTA itself does not aim or fire on our held ped (_IS_PED_AIMING / IS_PED_SHOOTING stayed 0,
// vise.log 2026-12-10 12:30), so the shots stay script shots.
constexpr uint64_t SET_CONTROL_VALUE = 0x045C4FA1175DA798ull;  // PAD::SET_CONTROL_VALUE_NEXT_FRAME i32, u32, f32 -> b
constexpr uint32_t kInputAim = 0xF84FA74Fu;

void force_aim() {
    vise::NativeCall c;
    c.push_i32(0);
    c.push_u32(kInputAim);
    c.push_f32(1.0f);
    nat(SET_CONTROL_VALUE, c, "SET_CONTROL_VALUE_NEXT_FRAME");
}

// 2026-12-10 review H1 / S8 (tick/frame beat probe): game frames between skating ticks, one GET_FRAME_COUNT per tick.
// INPUT_AIM forced with SET_CONTROL_VALUE_NEXT_FRAME lasts one frame, so a tick gap >= 2 leaves a frame unforced. While
// aiming, each such tick is logged ("beat:", first 50 per aim) to compare with the flicker times; gap-0 ticks (two
// ticks in one frame) and gap >= 2 ticks are counted for the lean line.
uint64_t gap0 = 0, gap2 = 0;
void beat_tick(bool riding) {
    static int32_t last = 0;
    static uint32_t logged = 0;
    static bool was_aiming = false;
    static int64_t aim_q = 0;
    if (!riding) {
        last = 0, was_aiming = false;
        return;
    }
    vise::NativeCall fc;
    const int32_t frame = nat(0x030EFF3E882056A7ull, fc, "GET_FRAME_COUNT") ? fc.return_i32(0) : 0;
    const int32_t frame_gap = last && frame ? frame - last : 1;
    last = frame;
    if (frame_gap == 0) ++gap0, ++stats::cur().dup;  // 2026-12-11 live stats: per second as well
    else if (frame_gap >= 2) ++gap2, ++stats::cur().skip;
    if (aiming && !was_aiming) logged = 0, aim_q = perf::now();
    was_aiming = aiming;
    if (aiming && frame_gap >= 2 && logged < 50) {
        ++logged;
        LOGI("beat: aim +%.1f ms: %d game frames since the last tick (frame %d)",
             static_cast<double>(perf::now() - aim_q) * 1e3 / static_cast<double>(g->qpc_freq.QuadPart), frame_gap, frame);
    }
}


// Tick, before skate_tick: changes the pad Skate gets.
void tick(const SvPad& pad, SvPad& run_pad, bool riding, bool on_board) {
    static bool was_on = false;
    const bool on = camera::g_gun.load();
    if (on != was_on) LOGI("gun mode %s", on ? "ON (LT aim, RT fire)" : "off");
    was_on = on;
    if (!on || !riding) return set_aim(false, !on ? "gun mode off" : "not riding");
    run_pad.left_trigger = 0;  // LT aims in gun mode (no left grab); RB stays GrabWorld
    if (!on_board) run_pad.right_trigger = 0;  // 2026-12-10: off the board RT is Skate's throw / board call: never in gun mode
    const ULONGLONG t = GetTickCount64();
    if (reload_until && t >= reload_until) {  // a started reload finishes even if LT was let go
        reload_until = 0;
        clip = clip_max;
        LOGI("gun: reloaded (%d)", clip);
    }
    const bool rb = pad.left_trigger > 128;  // LT held = aim (named rb from the RB version)
    if (rb && !aiming) {
        vise::NativeCall w;
        w.push_handle(player_ped());
        weapon = nat(HELD_WEAPON, w, "_GET_PED_CURRENT_HELD_WEAPON") ? w.return_u32(0) : 0;
        if (weapon == 0 || weapon == kUnarmed) {
            static ULONGLONG next_warn = 0;
            if (GetTickCount64() >= next_warn) {
                next_warn = GetTickCount64() + 3000;
                LOGI("gun: LT held but no weapon in hand (0x%08X): equip one on foot before skating", weapon);
            }
            return;
        }
    }
    if (rb && !aiming) load_clip(player_ped());
    // 2026-12-10 (user): aiming while standing (off the board, board in hand) drops the board, Skate 3's own drop
    // (OB_DropBoard: a full LT pull from not-full, offboard_intentions.rs); while riding nothing changes.
    {
        static int lt_ticks = 0;  // ticks left of the synthetic full LT pull
        // only while the board is in hand (possession 1): a second aim with the board on the ground sent the same
        // LT pull, which Skate reads as "call the board back" (user 2026-12-10)
        const bool held = g->life_have && g->life.board_possession == 1u;
        if (g->cfg.gun_drop_board && rb && !aiming && !on_board && held)
            lt_ticks = 3, LOGI("gun: aim while standing: dropping the board (Skate LT)");
        if (lt_ticks > 0) {
            --lt_ticks;
            run_pad.left_trigger = 255;
        }
    }
    set_aim(rb, rb ? "LT held" : "LT released");
    if (!aiming) return;
    run_pad.right_trigger = 0;  // RT fires, no grab
    run_pad.right_x = run_pad.right_y = 0;  // right stick turns GTA's camera, no tricks
    run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~kXB);  // B reloads while aiming (brake otherwise)
    {
        static bool prev_b = false;
        const bool b = (pad.buttons & kXB) && !(pad.buttons & kXLShoulder);  // LB + B toggles gun mode
        if (b && !prev_b && clip_weapon && !reload_until && clip < clip_max) {
            reload_until = t + static_cast<ULONGLONG>(g->cfg.gun_reload_ms);
            LOGI("gun: reload (%d of %d left, %d ms)", clip, clip_max, g->cfg.gun_reload_ms);
        }
        prev_b = b;
    }
    const ULONGLONG now = GetTickCount64();
    const bool rt = pad.right_trigger > 128;
    // 2026-12-10 (user): GTA's camera was left behind the rider after a few aims (forced aim suspected). Once a second:
    // gameplay camera to ped distance; past 12 m the forced aim (reticle) stops for the rest of this aim.
    static bool no_force = false;
    static ULONGLONG next_drift = 0;
    if (aim_started) no_force = false, next_drift = now + 1000, aim_started = false;
    if (now >= next_drift && !no_force) {
        next_drift = now + 1000;
        vise::NativeCall c;
        if (nat(GAMEPLAY_CAM_COORD, c, "GET_GAMEPLAY_CAM_COORD")) {
            const vise::Vec3 cp = c.return_vec3(0), pp = coords(player_ped());
            const float d = std::sqrt((cp.x - pp.x) * (cp.x - pp.x) + (cp.y - pp.y) * (cp.y - pp.y) + (cp.z - pp.z) * (cp.z - pp.z));
            if (d > 12.0f) {
                no_force = true;
                LOGW("gun: GTA camera left behind (%.1f m): forced aim (reticle) off for this aim", d);
            }
        }
    }
    // 2026-12-10 experiment (RE note 3c, #1): _SET_PED_FORCE_AIM(ped, 1) every tick (its bit is copied into the parent
    // task when the gun task 0x152 is made, then cleared). _IS_PED_AIMING feeds the camera hand-off.
    {
        const vise::NativeHandle pp = player_ped();
        if (g->cfg.gun_force_aim) {
            vise::NativeCall c;
            c.push_handle(pp);
            c.push_bool(true);
            nat(PED_FORCE_AIM, c, "_SET_PED_FORCE_AIM");
        }
        vise::NativeCall a;
        a.push_handle(pp);
        camera::g_gta_aiming.store(nat(IS_PED_AIMING, a, "_IS_PED_AIMING") && a.return_bool(0));
    }
    if (!no_force) force_aim();  // GTA's reticle
    if (rt && now >= next_shot && !reloading() && clip > 0) {
        next_shot = now + static_cast<ULONGLONG>(g->cfg.gun_interval_ms);
        --clip;
        fire(player_ped());
        if (clip == 0) {  // GTA reloads an empty gun by itself; so do we
            reload_until = now + static_cast<ULONGLONG>(g->cfg.gun_reload_ms);
            LOGI("gun: clip empty: reloading (%d ms)", g->cfg.gun_reload_ms);
        }
    }
}
}  // namespace gun

namespace nhv {
// CAMERA::GET_FINAL_RENDERED_CAM_COORD / _ROT / _FOV (profiles/natives.1.0.2.1.json, RVAs 0x03CD2F10 / 0x03CD3090 /
// 0x03CD2FD0); ROT(i32 order) in radians like GET_GAMEPLAY_CAM_ROT(2) [vise-menu]; FOV unit read at run time
constexpr uint64_t CAM_COORD = 0x13D4BE90ACAD1FDAull;  // -> v3
constexpr uint64_t CAM_ROT = 0x7A22D9359FD97A42ull;    // i32 order -> v3 (radians)
constexpr uint64_t CAM_FOV = 0xE1AF7095FB508868ull;    // -> f32
}  // namespace nhv

struct ViewTick {
    bool was_on = false;
    ULONGLONG next = 0, next_log = 0, next_local = 0, log_from = 0;
    double us_sum = 0, us_max = 0, local_us = 0;
    uint32_t runs = 0, locals = 0;
    float fov_raw = 0;
} g_vt;

// 0.8.5 (PORT.md section 27): while the runtime cannot take a push (not created yet / no sample), the view composes
// the same sources itself every 2 s (no clearance clipping, no marker tile): baked cells and rails show on foot too.
void view_compose_local() {
    static std::vector<SvHostTri> all;
    static std::vector<uint8_t> kinds, wk;
    const int64_t t0 = perf::now();
    all.clear();
    kinds.clear();
    const bool auto_coll = autocoll::on();  // 2026-12-09 auto collision switch
    if (g->smp.have && auto_coll) fine::filter_coarse(g->smp.tris, all);
    kinds.resize(all.size(), 0);
    if (auto_coll) fine::append(all);
    kinds.resize(all.size(), 1);
    bake::filter(all, 0, &kinds);
    bake::append(all, &kinds);
    wk.clear();
    if (auto_coll) walls::append(all, &wk);
    for (uint8_t k : wk) kinds.push_back(static_cast<uint8_t>(2 + k));
    kinds.resize(all.size(), 2);
    ramps::append(all, kinds);  // 2026-12-09 ramps
    dynamic::append_static(all, kinds, kStaticMoverKind);  // 2026-12-11 bridge-static
    orails::append_collision(all, &kinds);  // 2026-12-09 rail-editor
    rails::append(all, &kinds);
    drop_degenerate(all, kinds);
    const uint64_t h = hash_tris(all);
    if (!g_aim_only && cview::want_tris(h)) cview::publish_tris(all, kinds, h);  // 2026-12-09 dynobj: aim only
    g_vt.local_us += static_cast<double>(perf::now() - t0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    ++g_vt.locals;
}

// 0.8.5 (PORT.md section 27): the tick only reads the camera and hands over the small line sets; selection and
// projection run on the overlay thread (collision_view.cpp).
void view_tick(const vise::NativeHandle& pp) {
    const bool full = g_view_on.load() || bake_tool::wants_view() || rails::wants_view();  // aim / bake / rails editor
    // 2026-12-09 dynobj: the Review page's aim cursor alone shows only the tool lines (no collision triangles)
    const bool aim_only = !full && (aimmark::wants_view() || cview::g_dirs.load());  // 2026-12-10: directions = tool lines
    const bool on = full || aim_only;
    const ULONGLONG now = GetTickCount64();
    if (on && aim_only != g_aim_only) {  // full <-> aim only: drop the triangle copy (set_active(false) frees it)
        cview::set_active(false);
        cview::set_active(true);
    }
    g_aim_only = aim_only;
    if (on != g_vt.was_on) {
        g_vt.was_on = on;
        hud_overlay::view_set(on);
        cview::set_active(on);
        if (on) {
            LOGI("collision view ON (%s; window thread %s; invisible in exclusive fullscreen: use borderless). Colours: %s",
                 g_view_on.load()          ? "Show Skate collision"
                 : bake_tool::wants_view() ? "aim select / bake"
                 : rails::wants_view()     ? "rails editor"
                                           : "Review page aim cursor (tool lines only)",
                 hud_overlay::view_available() ? "running" : "NOT running (legend=hint?)", cview::legend().c_str());
            g_vt.next_log = now + 5000;
            g_vt.log_from = now;
            g_vt.next_local = 0;
        } else {
            LOGI("collision view off");
        }
    }
    if (!on) return;
    perf::Scope sc(perf::kView);
    const int64_t t0 = perf::now();
    if (!aim_only && cview::want_compose()) {  // the view has no triangles yet: compose now instead of waiting for a world change
        cview::compose_asked();
        push_host_world("collision view");
    }
    if (!aim_only && now >= g_vt.next_local) {  // 2026-12-09 dynobj: aim only = no triangles
        g_vt.next_local = now + 2000;
        // also when a push was refused (nothing under the skater) and the view is still empty
        if (!(g->run.live() && g->run.set_host_world && g->smp.have) || !cview::has_tris()) view_compose_local();
    }
    if (now >= g_vt.next) {
        g_vt.next = now + static_cast<ULONGLONG>(cview::refresh_ms());
        vise::NativeCall cc, cr, cf;
        bool cam_ok = nat(nhv::CAM_COORD, cc, "GET_FINAL_RENDERED_CAM_COORD");
        cr.push_i32(2);
        cam_ok = cam_ok && nat(nhv::CAM_ROT, cr, "GET_FINAL_RENDERED_CAM_ROT") &&
                 nat(nhv::CAM_FOV, cf, "GET_FINAL_RENDERED_CAM_FOV");
        if (cam_ok) {
            const vise::Vec3 cp = cc.return_vec3(0), rot = cr.return_vec3(0);
            float fov = cf.return_f32(0);
            g_vt.fov_raw = fov;
            if (fov > 3.2f) fov *= kDegToRad;  // degrees (GTA V style) -> radians
            if (std::isfinite(cp.x + cp.y + cp.z + rot.x + rot.z + fov) && fov >= 0.05f && fov <= 3.0f) {
                const vise::Vec3 pc = coords(pp);
                static std::vector<cview::Line> lines;
                static std::vector<hud_overlay::ViewSeg> scr;
                lines.clear();
                scr.clear();
                auto add = [&](const float a[3], const float b[3], uint8_t col, uint8_t wide, uint8_t layer) {
                    cview::Line l{{a[0], a[1], a[2]}, {b[0], b[1], b[2]}, col, wide, layer};
                    lines.push_back(l);
                };
                // aim crosshair / region / marks (tools), layer outlines + the last bake's preview (baked), ridges (rails)
                bake_tool::view_lines(
                    [&](const float a[3], const float b[3], uint8_t col) {
                        const uint8_t layer = (col == 5 || col == 8) ? cview::kBaked : col == 4 ? cview::kRails : cview::kTool;
                        add(a, b, col, 0, layer);
                    },
                    pc.x, pc.y);
                // custom rails (11 / 9 inactive) = rails; editor draft (12) and the last snap (10) = tools
                rails::view_lines(
                    [&](const float a[3], const float b[3], uint8_t col) {
                        add(a, b, col, col == 12 ? 1 : 0, (col == 12 || col == 10) ? cview::kTool : cview::kRails);
                    },
                    pc.x, pc.y);
                if (cview::layer_on(cview::kClear))
                    rails::view_volumes([&](const float a[3], const float b[3], uint8_t col) { add(a, b, col, 0, cview::kClear); },
                                        pc.x, pc.y, 40.0f);
                // 2026-12-09 debuglegend: cars / NPCs (kDyn, red) and props sent as dynamic bodies (kDynObj, green)
                // are separate Debug rows: same body records, drawn apart
                for (const int dl : {static_cast<int>(cview::kDyn), static_cast<int>(cview::kDynObj)}) {
                    if (!cview::layer_on(dl)) continue;
                    const bool objs = dl == cview::kDynObj;
                    const uint8_t dcol = objs ? cview::kColDynObj : cview::kColDyn;
                    const uint8_t dlay = static_cast<uint8_t>(dl);
                    static std::vector<SvBox> boxes;
                    boxes.clear();
                    dynamic::boxes(boxes, objs ? 2 : 1);
                    for (const SvBox& bx : boxes) {
                        const float qx = bx.rotation.x, qy = bx.rotation.y, qz = bx.rotation.z, qw = bx.rotation.w;
                        auto rotv = [&](float x, float y, float z, float o[3]) {  // q * v * q^-1
                            const float tx = 2 * (qy * z - qz * y), tyy = 2 * (qz * x - qx * z), tz = 2 * (qx * y - qy * x);
                            o[0] = x + qw * tx + (qy * tz - qz * tyy);
                            o[1] = y + qw * tyy + (qz * tx - qx * tz);
                            o[2] = z + qw * tz + (qx * tyy - qy * tx);
                        };
                        float cn[8][3];
                        for (int k = 0; k < 8; ++k) {
                            float w[3];
                            rotv((k & 1 ? 1 : -1) * bx.half_extents.x, (k & 2 ? 1 : -1) * bx.half_extents.y,
                                 (k & 4 ? 1 : -1) * bx.half_extents.z, w);
                            cn[k][0] = bx.center.x + w[0], cn[k][1] = bx.center.y + w[1], cn[k][2] = bx.center.z + w[2];
                        }
                        static const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
                        for (const auto& ed : e) add(cn[ed[0]], cn[ed[1]], dcol, 0, dlay);
                    }
                    // 2026-12-09 entity bounds: exact car / prop shapes (their boxes are left out of dynamic::boxes)
                    dynamic::exact_lines([&](const float a[3], const float b[3]) { add(a, b, dcol, 0, dlay); }, objs ? 2 : 1);
                    // 2026-12-09 dynbounds: ped body parts / columns (peds sent as parts have no box)
                    if (!objs)
                        dynamic::ped_part_lines([&](const float a[3], const float b[3]) { add(a, b, dcol, 0, dlay); });
                    // end 2026-12-09 entity bounds
                }
                // 2026-12-09 (user): the runtime's own skater / board world-collision primitives in the orientation
                // the solve uses (sv_get_collision_shapes), + axis gizmos (x red, y green, z blue, tool lines so they
                // keep their colours): board deck frame and Skate's skater frame from SvOutput, and the GTA ped's
                // frame in violet (yaw only: SET_ENTITY_HEADING; its collision is off while held, apply_hold)
                const bool show_sk = cview::layer_on(cview::kSkater), show_bd = cview::layer_on(cview::kBoard);
                Runtime& rr = g->run;
                if ((show_sk || show_bd) && rr.live() && g->skate == SkateState::active) {
                    if (rr.collision_shapes) {
                        static SvCollisionShape shp[128];
                        uint32_t n = 0;
                        auto f = [&] { n = rr.collision_shapes(rr.rt, shp, 128); };
                        if (!guarded(f)) return runtime_fault("sv_get_collision_shapes");
                        for (uint32_t i = 0; i < n && i < 128; ++i) {
                            const bool board_shape = shp[i].owner == 0;
                            if (!(board_shape ? show_bd : show_sk)) continue;
                            const uint8_t lay = board_shape ? cview::kBoard : cview::kSkater;
                            const uint8_t col = board_shape ? cview::kColBoard : cview::kColSkater;
                            shapes::lines(shp[i], [&](const float a[3], const float b[3]) { add(a, b, col, 0, lay); });
                        }
                    }
                    auto gizmo = [&](const SvVec3& o, const SvQuat& q, float len, int one_col) {
                        const float qx = q.x, qy = q.y, qz = q.z, qw = q.w;
                        const float ax[3][3] = {{1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy + qw * qz), 2 * (qx * qz - qw * qy)},
                                                {2 * (qx * qy - qw * qz), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz + qw * qx)},
                                                {2 * (qx * qz + qw * qy), 2 * (qy * qz - qw * qx), 1 - 2 * (qx * qx + qy * qy)}};
                        static const uint8_t kAxisCol[3] = {6, 1, 0};  // red, green, blue
                        const float a[3] = {o.x, o.y, o.z};
                        for (int k = 0; k < 3; ++k) {
                            const float b[3] = {o.x + ax[k][0] * len, o.y + ax[k][1] * len, o.z + ax[k][2] * len};
                            add(a, b, one_col >= 0 ? static_cast<uint8_t>(one_col) : kAxisCol[k], 1, cview::kTool);
                        }
                    };
                    const SvOutput& o = g->out;
                    if (show_bd) gizmo(o.board_position, o.board_rotation, 0.5f, -1);
                    if (show_sk) {
                        gizmo(o.skater_position, o.skater_rotation, 0.8f, -1);
                    }
                }
                // 2026-12-10 (user): the GTA ped's own collision, apart from Skate's skater shapes. shortcut: an
                // upright capsule (radius 0.35 m, feet at origin - ped_z_offset, top 0.8 m above the origin) plus its
                // heading, not the engine's real bound; read the bound from the ped if this needs to be exact.
                if (cview::layer_on(cview::kGtaPed) && std::isfinite(pc.x + pc.y + pc.z)) {
                    constexpr float kR = 0.35f;
                    const float z0 = pc.z - g->cfg.ped_z_offset + kR, z1 = pc.z + 0.8f - kR;
                    constexpr int kSeg = 12;
                    for (int i = 0; i < kSeg; ++i) {
                        const float a0 = 6.2831853f * i / kSeg, a1 = 6.2831853f * (i + 1) / kSeg;
                        for (float z : {z0, z1}) {
                            const float p0[3] = {pc.x + kR * std::cos(a0), pc.y + kR * std::sin(a0), z};
                            const float p1[3] = {pc.x + kR * std::cos(a1), pc.y + kR * std::sin(a1), z};
                            add(p0, p1, 12, 0, cview::kGtaPed);
                        }
                        if (i % 3 == 0) {
                            const float b0[3] = {pc.x + kR * std::cos(a0), pc.y + kR * std::sin(a0), z0};
                            const float b1[3] = {b0[0], b0[1], z1};
                            add(b0, b1, 12, 0, cview::kGtaPed);
                        }
                    }
                    const float h = heading_rad(pp);
                    if (std::isfinite(h)) {
                        const float a[3] = {pc.x, pc.y, pc.z};
                        const float b[3] = {pc.x - std::sin(h) * 0.8f, pc.y + std::cos(h) * 0.8f, pc.z};
                        add(a, b, 12, 1, cview::kGtaPed);
                    }
                }
                // 2026-12-09 dynobj: Review page aim cursor (hit cross, the hit object's box; dot + label on screen)
                aimmark::view_lines([&](const float a[3], const float b[3], uint8_t col) { add(a, b, col, 0, cview::kTool); });
                // 2026-12-10 (user): Debug "Show directions": flat arrows at the ped, one height and colour each, for
                // the headings the placement, the animation and the aim actually use (GTA heading: forward (-sin, cos)).
                if (cview::g_dirs.load()) {
                    const SvOutput& o = g->out;
                    float h_skate = NAN, h_board = NAN, h_pelvis = NAN;
                    if (g->run.live()) {
                        h_skate = wrap_pi((o.skater_heading_degrees + 180.0f) * kDegToRad);
                        const SvQuat& q = o.board_rotation;  // nose = q * (0, 1, 0)
                        const float nx = 2.0f * (q.x * q.y - q.w * q.z), ny = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
                        if (nx * nx + ny * ny > 1e-4f) h_board = std::atan2(-nx, ny);
                        float b = 0.0f;
                        if (pose::body_heading(b)) h_pelvis = b;
                    }
                    const float h_ped = heading_rad(pp), h_cam = rot.z;
                    struct Dir { float h; uint8_t col; float z; float len; const char* name; };
                    const Dir dirs[] = {{h_ped, 7, 0.15f, 1.6f, "GTA ped (white)"},
                                        {h_skate, 3, 0.30f, 1.4f, "Skate heading+180 (yellow)"},
                                        {h_board, 2, -0.85f, 1.2f, "board nose (orange)"},
                                        {h_pelvis, 1, 0.0f, 1.2f, "Skate pelvis (green)"},
                                        {h_cam, 5, 0.55f, 2.0f, "camera / aim (cyan)"}};
                    for (const Dir& d : dirs) {
                        if (!std::isfinite(d.h + pc.x + pc.y + pc.z)) continue;
                        const float fx = -std::sin(d.h), fy = std::cos(d.h);
                        const float a[3] = {pc.x, pc.y, pc.z + d.z};
                        const float t[3] = {pc.x + fx * d.len, pc.y + fy * d.len, pc.z + d.z};
                        add(a, t, d.col, 1, cview::kTool);
                        for (int sgn = -1; sgn <= 1; sgn += 2) {  // arrow head
                            const float hx = -std::sin(d.h + sgn * 2.6f), hy = std::cos(d.h + sgn * 2.6f);
                            const float e[3] = {t[0] + hx * 0.25f, t[1] + hy * 0.25f, t[2]};
                            add(t, e, d.col, 1, cview::kTool);
                        }
                    }
                    {  // 2026-12-10 (user): legend, bottom right (screen units: +-1 = half height; 16:9 edge 1.78)
                        const struct { uint8_t col; const char* t; } leg[] = {
                            {7, "WHITE  - GTA PED (MINIMAP)"}, {3, "YELLOW - SKATE HEADING+180"},
                            {2, "ORANGE - BOARD NOSE"}, {1, "GREEN  - SKATE PELVIS"}, {5, "CYAN   - CAMERA / AIM"}};
                        float ly = -0.62f;
                        for (const auto& e : leg) {
                            aimmark::screen_text(scr, 0.62f, ly, 0.045f, e.t, e.col);
                            ly -= 0.075f;
                        }
                    }
                    static ULONGLONG next_dir_log = 0;
                    if (now >= next_dir_log) {
                        next_dir_log = now + 1000;
                        auto deg = [](float r) { return std::isfinite(r) ? r * kRadToDeg : NAN; };
                        LOGI("directions: GTA ped %.1f | Skate heading+180 %.1f | board nose %.1f | Skate pelvis %.1f | "
                             "camera %.1f deg | aiming %d, state '%s'",
                             deg(h_ped), deg(h_skate), deg(h_board), deg(h_pelvis), deg(h_cam), camera::g_yield.load() ? 1 : 0,
                             g->run.live() ? o.state_utf8 : "-");
                    }
                }
                aimmark::view_screen(scr);
                bake_tool::view_screen(scr);
                cview::FrameIn f;
                f.cam[0] = cp.x, f.cam[1] = cp.y, f.cam[2] = cp.z;
                f.rot[0] = rot.x, f.rot[1] = rot.y, f.rot[2] = rot.z;
                f.fov = fov;
                f.player[0] = pc.x, f.player[1] = pc.y, f.player[2] = pc.z;
                cview::publish_frame(f, lines, scr);
                ++g_vt.runs;
            }
        }
    }
    const double us = static_cast<double>(perf::now() - t0) * 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    g_vt.us_sum += us;
    g_vt.us_max = std::max(g_vt.us_max, us);
    if (now >= g_vt.next_log) {
        const double secs = std::max(0.001, (now - g_vt.log_from) / 1000.0);
        g_vt.next_log = now + 5000;
        g_vt.log_from = now;
        hud_overlay::WindowStats ws;
        hud_overlay::window_stats(ws);
        cview::Stats cs;
        cview::stats(cs);
        LOGI("collision view: selected baked %u of %u in range, auto-generated %u of %u, rails %u of %u, static objects %u "
             "of %u (of %u composed triangles; layers baked %s, auto %s, rails %s, clearance %s, cars/peds %s, static "
             "objects %s, dynamic objects %s); %u world lines -> %u segments "
             "(%u behind the camera, %u outside the screen) | script thread: %.0f us/s (max %.0f us in a tick; %u camera "
             "refreshes; set copies %llu = %.0f us; local composes %u = %.0f us) | overlay thread: build %.0f us avg, %.0f "
             "max over %llu, %llu selections %.0f us avg; window %s, %llu draws, %.0f us drawing | FOV raw %.3f (%s)",
             cs.sel[0], cs.in_range[0], cs.sel[1], cs.in_range[1], cs.sel[2], cs.in_range[2], cs.sel[3], cs.in_range[3],
             cs.total,
             cview::layer_on(cview::kBaked) ? "on" : "off", cview::layer_on(cview::kAuto) ? "on" : "off",
             cview::layer_on(cview::kRails) ? "on" : "off", cview::layer_on(cview::kClear) ? "on" : "off",
             cview::layer_on(cview::kDyn) ? "on" : "off", cview::layer_on(cview::kStatic) ? "on" : "off",
             cview::layer_on(cview::kDynObj) ? "on" : "off", cs.lines, cs.segs, cs.behind, cs.clipped, g_vt.us_sum / secs,
             g_vt.us_max, g_vt.runs, static_cast<unsigned long long>(cs.publishes), cs.publish_us, g_vt.locals,
             g_vt.local_us, cs.builds ? cs.build_us / static_cast<double>(cs.builds) : 0.0, cs.build_us_max,
             static_cast<unsigned long long>(cs.builds), static_cast<unsigned long long>(cs.selects),
             cs.selects ? cs.select_us / static_cast<double>(cs.selects) : 0.0, ws.view_exists ? "shown" : "NOT shown",
             static_cast<unsigned long long>(ws.view_draws), ws.view_us, g_vt.fov_raw,
             g_vt.fov_raw > 3.2f ? "degrees" : "radians");
        g_vt.us_sum = g_vt.us_max = g_vt.local_us = 0;
        g_vt.runs = g_vt.locals = 0;
    }
}

// 2026-12-11 live stats (stats.hpp): the finished second's record, from counters only (one sv_get_stats call: atomic
// reads in the runtime). The modules with their own 1 s blocks (rails, dynamic) and the push fill their parts.
void stats_second(const perf::Window& w, bool riding) {
    static const int64_t q0 = perf::now();
    static PushStats prev{};
    static SvStats sk_prev{};
    static bool have_prev = false;
    static HMODULE mod = nullptr;
    static SvGetStatsFn fn = nullptr;
    const int64_t t0 = perf::now();
    const double f = static_cast<double>(g->qpc_freq.QuadPart);
    stats::Rec& r = stats::cur();
    r.t = static_cast<double>(t0 - q0) / f;
    r.riding = riding;
    r.ticks = w.ticks, r.frame_avg_ms = w.frame_avg_ms, r.frame_max_ms = w.frame_max_ms, r.gap_avg_ms = w.gap_avg_ms;
    r.gap_max_ms = w.gap_max_ms, r.tick_avg_us = w.tick_avg_us, r.tick_max_us = w.tick_max_us;
    r.push_sent = static_cast<uint32_t>(g_push.sent - prev.sent), r.push_same = static_cast<uint32_t>(g_push.same - prev.same);
    r.push_deferred = static_cast<uint32_t>(g_push.deferred - prev.deferred);
    prev = g_push;
    Runtime& rt = g->run;
    if (rt.live()) {
        if (mod != rt.mod) mod = rt.mod, fn = reinterpret_cast<SvGetStatsFn>(GetProcAddress(mod, "sv_get_stats"));
        SvStats s{};
        s.size = sizeof(s);
        uint32_t ok = 0;
        auto call = [&] { ok = fn(rt.rt, &s); };
        if (fn && guarded(call) && ok) {
            // the first read only sets the baseline (the counters run since the DLL loaded, across hot reloads)
            if (have_prev) r.have_sk = true, r.sk = s, r.sk_prev = sk_prev;
            sk_prev = s, have_prev = true;
        }
    }
    if (const unsigned long e = stats::write_error())
        LOGW("live stats: writing skate-stats.jsonl failed (error %lu); logged once, records may be missing", e);
    r.stats_us = static_cast<double>(perf::now() - t0) * 1e6 / f;
    stats::submit();
}

void perf_log_second(bool riding) {
    static uint64_t prev_calls = 0, prev_matches = 0, prev_busy = 0;
    static PushStats prev_push{};
    std::string extra[5];
    pose::Perf pp;
    pose::perf(pp);
    skel::HookPerf hp;
    skel::hook_perf(hp);
    char b[640];
    std::snprintf(b, sizeof(b),
                  "pose tick: %llu runs (%llu skating), avg %.0f us, max %.0f us, sv_get_character_pose %.0f us avg "
                  "(%u bones); resolves %llu (engine calls) + %llu from the cache; %.0f frame entries per tick; publish "
                  "to the hook %s",
                  static_cast<unsigned long long>(pp.ticks), static_cast<unsigned long long>(pp.skate_ticks),
                  pp.ticks ? pp.tick_us / pp.ticks : 0.0, pp.tick_max_us, pp.ticks ? pp.getpose_us / pp.ticks : 0.0,
                  pp.bones, static_cast<unsigned long long>(pp.resolves), static_cast<unsigned long long>(pp.cached),
                  pp.skate_ticks ? static_cast<double>(pp.entries) / pp.skate_ticks : 0.0, pose::publish() ? "on" : "OFF");
    extra[0] = b;
    std::snprintf(b, sizeof(b),
                  "pose hook: writer calls %llu/s (player %llu, busy skips %llu), %s; player calls timed %llu: ours "
                  "%.1f us avg (pre %.1f + post %.1f), max %.0f us, original writer %.1f us avg; other peds' writer "
                  "%.1f us avg (sampled %llu); VirtualQuery in the hook %llu",
                  static_cast<unsigned long long>(hp.calls - prev_calls),
                  static_cast<unsigned long long>(hp.matches - prev_matches),
                  static_cast<unsigned long long>(hp.busy - prev_busy),
                  hp.pass ? "PASS-THROUGH" : (hp.target ? "posing" : "no target"),
                  static_cast<unsigned long long>(hp.timed), hp.timed ? (hp.pre_us + hp.post_us) / hp.timed : 0.0,
                  hp.timed ? hp.pre_us / hp.timed : 0.0, hp.timed ? hp.post_us / hp.timed : 0.0, hp.max_ours_us,
                  hp.timed ? hp.orig_us / hp.timed : 0.0, hp.other_n ? hp.other_us / hp.other_n : 0.0,
                  static_cast<unsigned long long>(hp.other_n), static_cast<unsigned long long>(hp.vq_calls));
    extra[1] = b;
    prev_calls = hp.calls, prev_matches = hp.matches, prev_busy = hp.busy;
    hud_overlay::WindowStats ws;
    hud_overlay::window_stats(ws);
    std::snprintf(b, sizeof(b),
                  "windows: legend %s (%s), collision view %s; window thread %.0f us busy over %llu loops",
                  ws.legend_exists ? "EXISTS" : "none", ws.allowed ? "allowed" : "switched off",
                  ws.view_exists ? "EXISTS" : "none", ws.thread_us, static_cast<unsigned long long>(ws.loops));
    extra[2] = b;
    std::snprintf(b, sizeof(b),
                  "host world: %llu pushes sent, %llu skipped (same set), %llu deferred (push_min_ms %d); compose %.0f "
                  "us, sv_set_host_world %.0f us; last %u triangles (%u baked) | rail clearance on the job thread: "
                  "%llu requests while a set was out, %llu results dropped (rails changed meanwhile), since start",
                  static_cast<unsigned long long>(g_push.sent - prev_push.sent),
                  static_cast<unsigned long long>(g_push.same - prev_push.same),
                  static_cast<unsigned long long>(g_push.deferred - prev_push.deferred), g_push_min_ms,
                  g_push.compose_us - prev_push.compose_us, g_push.send_us - prev_push.send_us, g_push.last_tris,
                  g_push.last_baked, static_cast<unsigned long long>(g_push_waited),
                  static_cast<unsigned long long>(g_push_stale));
    extra[3] = b;
    prev_push = g_push;
    std::snprintf(b, sizeof(b),
                  "switches: walls rays %s, fine probes %s, rails %s, cars/peds %s, runtime verbose %s, pose %s, hook "
                  "pass-through %s, baked cells %s, collision view %s",
                  walls::rays() ? "on" : "PAUSED", g_fine_probes.load() ? "on" : "PAUSED", rails::enabled() ? "on" : "OFF",
                  dynamic::enabled() ? "on" : "OFF", g_rt_verbose.load() ? "ON" : "off", pose::enabled() ? "on" : "OFF",
                  hp.pass ? "ON" : "off", bake::enabled() ? "on" : "off", g_view_on.load() ? "ON" : "off");
    extra[4] = b;
    perf::log_second(riding, extra, 5);
}

// 2026-12-09 lean (garments result 16): our per-tick cost while skating, one line every 5 s: the pose tick
// (resolve + sv_get_character_pose + publish), the garment / cloth / secmo / ainj / bonewatch ticks, and our part of
// the two hooks (pose writer, cloth job) from skel::lean_perf.
void lean_note(bool skating, int64_t pose_q, int64_t rest_q) {
    static uint64_t n = 0, next = 0;
    static double pose_sum = 0, pose_max = 0, rest_sum = 0, rest_max = 0;
    const double f = 1e6 / static_cast<double>(g->qpc_freq.QuadPart);
    const uint64_t now = GetTickCount64();
    if (!skating) {
        n = 0, pose_sum = pose_max = rest_sum = rest_max = 0, next = now + 5000;
        gun::gap0 = gun::gap2 = 0;
        return;
    }
    const double pu = static_cast<double>(pose_q) * f, ru = static_cast<double>(rest_q) * f;
    ++n, pose_sum += pu, rest_sum += ru, pose_max = std::max(pose_max, pu), rest_max = std::max(rest_max, ru);
    if (now < next) return;
    if (next == 0) {
        next = now + 5000;
        return;
    }
    next = now + 5000;
    skel::LeanPerf lp;
    skel::lean_perf(lp);
    logf(VISE_LOG_INFO, "lean (5 s): %llu ticks (game frames since the last tick: 0 in %llu, 2+ in %llu); pose tick %.0f us "
             "avg / %.0f max; garment+cloth+diag ticks %.0f us avg / %.0f "
             "max; pose writer hook (ours, player) %.1f us avg / %.0f max over %llu calls; cloth job hook (ours) %.1f us "
             "avg / %.0f max over %llu jobs",
             static_cast<unsigned long long>(n), static_cast<unsigned long long>(gun::gap0),
             static_cast<unsigned long long>(gun::gap2), pose_sum / static_cast<double>(n), pose_max,
             rest_sum / static_cast<double>(n), rest_max, lp.writer_avg_us, lp.writer_max_us,
             static_cast<unsigned long long>(lp.writer_n), lp.cloth_avg_us, lp.cloth_max_us,
             static_cast<unsigned long long>(lp.cloth_n));
    // 2026-12-09 result 17: where the pose tick and the cloth hook spend it
    pose::Perf pf;
    pose::perf(pf);
    const double pt = pf.ticks ? static_cast<double>(pf.ticks) : 1.0;
    logf(VISE_LOG_INFO,
         "lean (5 s) split: pose tick = resolve %.0f + sv_get_character_pose %.0f + rest (frame build, publish) %.0f us "
         "[entity/root reads %.0f, pass 1+2 %.0f, publish %.0f] avg over %llu ticks (%llu resolves, %llu "
         "cached); cloth hook per path: other peds %.1f us avg / %.0f max (%llu), player A %.1f / %.0f (%llu), player B "
         "(left to GTA) %.1f / %.0f (%llu), player other %.1f / %.0f (%llu)",
         pf.resolve_us / pt, pf.getpose_us / pt, (pf.tick_us - pf.resolve_us - pf.getpose_us) / pt, pf.read_us / pt,
         pf.pass_us / pt, pf.pub_us / pt,
         static_cast<unsigned long long>(pf.ticks), static_cast<unsigned long long>(pf.resolves),
         static_cast<unsigned long long>(pf.cached), lp.path_avg_us[0], lp.path_max_us[0],
         static_cast<unsigned long long>(lp.path_n[0]), lp.path_avg_us[1], lp.path_max_us[1],
         static_cast<unsigned long long>(lp.path_n[1]), lp.path_avg_us[2], lp.path_max_us[2],
         static_cast<unsigned long long>(lp.path_n[2]), lp.path_avg_us[3], lp.path_max_us[3],
         static_cast<unsigned long long>(lp.path_n[3]));
    n = 0, pose_sum = pose_max = rest_sum = rest_max = 0;
    gun::gap0 = gun::gap2 = 0;
}

void VISE_CALL on_pose_toggle(void*, int32_t on) { pose::set_enabled(on != 0); }

void VISE_CALL on_world_toggle(void*, int32_t on) {  // atomics only; the tick logs the change
    walls::set_enabled(on != 0);
    fine::set_enabled(on != 0);
    rails::set_enabled(on != 0);
    dynamic::set_enabled(on != 0);
}

void VISE_CALL on_action(void* user) {
    if (g) g->reqs.fetch_or(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(user)));
}

// 2026-12-11 menu-cleanup (user): the skate menu (pad_menu.cpp, LB + d-pad right) is the home of every option; VISE Menu
// keeps one small fallback page: Start, Stop, Open skate menu, Status. Gone from VISE Menu: the pages Skate: debug /
// bake / bake detail / size / radius / rails editor / card position. Their rows live in the skate menu (Settings,
// Rails editor, Debug), except the ones removed for good: A/B Keep cars, the three input probes, Sample ground now,
// Camera: next vignette fix, the bake actions (aimed / area / marks / cleanup / detail / size / radius), card height.

#include "native_ride.inl"
void try_attach_menu() {
    Plugin& p = *g;
    if (p.menu) return;
    const ULONGLONG now = GetTickCount64();
    if (now < p.next_menu_try) return;
    p.next_menu_try = now + 3000;
    HMODULE m = GetModuleHandleW(L"vise-menu.asi");
    if (!m) return;
    if (!pad_menu::vise_pages()) {  // 2026-12-09 padmenu: ini pad_menu_vise_pages=0 hides the VISE Menu pages
        static bool logged = false;
        if (!logged) LOGI("VISE Menu pages not mounted (ini pad_menu_vise_pages=0): the pad card is the only menu");
        logged = true;
        return;
    }
    auto get = reinterpret_cast<GetMenuExtFn>(GetProcAddress(m, "vise_menu_get_ext_v1"));
    if (!get) return;
    const MenuExtV1* ext = get();
    if (!ext || ext->size < kMenuExtV10Size || ext->abi_major != 1) return;
    // review M2: the card ignores the pad while VISE Menu is open; without is_menu_open (ABI 1.0) the row is left out
    const bool has_open = ext->size >= sizeof(MenuExtV1) && ext->is_menu_open;
    if (ext->register_submenu(kPageId, "Skate",
                              pad_menu::on_phone() ? "Skate 3 skating. Everything else is in the Skate app on the phone. Log: [skate]."
                                                   : "Skate 3 skating. Everything else is in the skate menu: LB + d-pad right (default) on the pad (Board, "
                                                     "Teleport, Settings, Park editor, Debug). Log: [skate].",
                              &p.page) != VISE_OK)
        return;
    const bool sl = pad_menu::start_left();  // 2026-12-09 cardstyle2: the chord's side follows pad_menu_start_dpad
    const struct {
        const char* label;
        const char* desc;
        Req r;
    } rows[] = {
        {"Start skating", "Takes the board out, or puts it away.", kRStart},
        {"Stop skating", "Stops skating, restores the camera and player.", kRStop},
        {"Open skate menu", sl ? "Opens / closes the skate menu (also: LB + d-pad right). It takes the pad once VISE Menu is closed."
                               : "Opens / closes the skate menu (also: LB + d-pad left). It takes the pad once VISE Menu is closed.",
         kRMenu},
        {"Status (logged)", "Logs the full status ([skate] in the log).", kRStatus},
    };
    for (const auto& row : rows) {
        menu_handle_t h = 0;
        if (row.r == kRMenu && (!has_open || pad_menu::on_phone())) continue;
        if (p.item_count < static_cast<int>(std::size(p.items)) &&
            ext->register_action(kPageId, row.label, row.desc, &on_action,
                                 reinterpret_cast<void*>(static_cast<uintptr_t>(row.r)), &h) == VISE_OK)
            p.items[p.item_count++] = h;
    }
    p.menu = ext;
    native_ride::mount(p,ext);
    LOGI("VISE Menu page 'Skate' mounted (%d rows: start, stop, %sstatus)", p.item_count,
         pad_menu::on_phone() ? "" : has_open ? "open skate menu, " : "[no 'Open skate menu': vise-menu ext ABI 1.0, no is_menu_open] ");
}

void detach_menu() noexcept {
    if (!g->menu) return;
    if (!GetModuleHandleW(L"vise-menu.asi")) {
        g->menu = nullptr;
        return;
    }
    for (int i = 0; i < g->item_count; ++i) g->menu->unregister_item(g->items[i]);
    g->item_count = 0;
    if(g->settings_page) g->menu->unregister_submenu(g->settings_page);
    if (g->page) g->menu->unregister_submenu(g->page);
    g->menu = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------
// 2026-12-10 test bridge commands (test_bridge.cpp queues them; run here, in the tick). docs/testing.md.
// ---------------------------------------------------------------------------------------------------------------

int tp_pick = -1;  // 2026-12-10 (user): the saved teleport to go to (-1 = the skate park)
float tp_xyzh[4] = {NAN, 0, 0, 0};  // 2026-12-11 test bridge: a coordinate teleport (x NaN = none), heading in degrees

std::string test_command(const mini_json::Value& c) {
    using testbridge::escape;
    const std::string cmd = c.str_or("cmd", "");
    auto err = [](const std::string& e) { return "{\"ok\":false,\"error\":\"" + escape(e) + "\"}"; };
    char b[4096];
    if (cmd == "ping") return std::string("{\"ok\":true,\"version\":\"") + kVersion + "\"}";
    if (cmd == "mark") {
        LOGI("TEST MARK: %s", c.str_or("text", "").c_str());
        return "{\"ok\":true}";
    }
    if (cmd == "skate") {
        const std::string to = c.str_or("to", "");
        if (to != "on" && to != "off") return err("skate needs \"to\": \"on\" | \"off\"");
        g->reqs.fetch_or(to == "on" ? kRStart : kRStop);  // the chord / menu path, later this tick
        return "{\"ok\":true,\"requested\":\"" + to + "\"}";
    }
    if (cmd == "teleport") {  // the card's Teleport path (kRPark: preload, place on the ground, arrive on the board)
        if (skate_ui::park_busy()) return err("a teleport is already running");
        const std::string name = c.str_or("name", "");
        if (!name.empty()) {
            int i = 0;
            for (; i < teleports::count(); ++i)
                if (_stricmp(teleports::name(i), name.c_str()) == 0) break;
            if (i == teleports::count()) return err("no teleport named '" + name + "' (teleports.txt / teleports_user.txt)");
            tp_pick = i;
            teleports::get(i, tp_xyzh, tp_xyzh[3]);
        } else {
            tp_xyzh[0] = static_cast<float>(c.num_or("x", NAN));
            tp_xyzh[1] = static_cast<float>(c.num_or("y", NAN));
            tp_xyzh[2] = static_cast<float>(c.num_or("z", NAN));
            tp_xyzh[3] = static_cast<float>(c.num_or("heading_deg", 0));
            if (!std::isfinite(tp_xyzh[0] + tp_xyzh[1] + tp_xyzh[2] + tp_xyzh[3]))
                return tp_xyzh[0] = NAN, err("teleport needs \"name\" or x, y, z (+ heading_deg)");
        }
        g->reqs.fetch_or(kRPark);  // later this tick; poll state.teleporting
        std::snprintf(b, sizeof(b), "{\"ok\":true,\"to\":[%.3f,%.3f,%.3f],\"heading_deg\":%.2f}", tp_xyzh[0], tp_xyzh[1],
                      tp_xyzh[2], tp_xyzh[3]);
        if (!name.empty()) tp_xyzh[0] = NAN;  // by name: tp_pick carries it
        return b;
    }
    if (cmd == "rails_nearest") {  // the World menu's "Log nearest rails" (5 lines in vise.log, next rails tick)
        rails::menu_log_nearest(nullptr);
        return "{\"ok\":true}";
    }
    if (cmd == "give_weapon")  // GIVE_WEAPON_TO_PED is async in 1.0.2.1 (task-token pattern, CLAUDE.md rule 5)
        return err("give_weapon is not implemented (async native, needs the task-token pattern): equip a weapon by hand");
    if (cmd == "native") {
        uint64_t hash = 0;
        const mini_json::Value* hv = c.get("hash");
        if (!hv || !testbridge::parse_u64(*hv, hash)) return err("native needs \"hash\": \"0x...\"");
        if (testbridge::refused(hash)) return err("refused: this native crashes or is async (CLAUDE.md rules 5, 6)");
        std::vector<testbridge::Arg> args;
        std::string e;
        if (!testbridge::parse_args(c.get("args"), args, e)) return err(e);
        if (testbridge::cell_count(args) > VISE_NATIVE_MAX_ARGS) return err("too many argument cells");
        vise::NativeCall call;
        for (const auto& a : args) {
            if (a.kind == testbridge::Arg::Cell) call.push_u64(a.lo);
            else if (a.kind == testbridge::Arg::PlayerPed) call.push_handle(player_ped());
            else if (a.kind == testbridge::Arg::Handle) call.push_handle({a.lo, a.hi});
            else call.push_vec3({a.v[0], a.v[1], a.v[2]});
        }
        const vise_status_t st = vise::Host(g->host).invoke_native(hash, call);
        std::string r = std::string("{\"ok\":") + (st == VISE_OK ? "true" : "false") + ",\"status\":\"" +
                        vise_status_name(st) + "\",\"cells\":[";
        std::string f = "],\"f32\":[", i = "],\"i32\":[";
        const uint32_t n = std::min<uint32_t>(call.ctx.return_count, VISE_NATIVE_MAX_RETURNS);
        for (uint32_t k = 0; k < n; ++k) {
            const char* sep = k ? "," : "";
            std::snprintf(b, sizeof(b), "%s\"0x%016llX\"", sep, static_cast<unsigned long long>(call.return_u64(k)));
            r += b;
            const float fv = call.return_f32(k);
            std::snprintf(b, sizeof(b), std::isfinite(fv) ? "%s%.6g" : "%snull", sep, fv);
            f += b;
            i += sep + std::to_string(call.return_i32(k));
        }
        return r + f + i + "]}";
    }
    if (cmd == "state") {
        const vise::NativeHandle ped = player_ped();
        const vise::Vec3 at = coords(ped);
        vise::NativeCall a, tk, fc;
        a.push_handle(ped);
        tk.push_handle(ped);
        tk.push_i32(0x152);
        const int ped_aim = nat(gun::IS_PED_AIMING, a, "_IS_PED_AIMING") ? a.return_bool(0) : -1;
        const int task = nat(0x3855BEAA4F89FCCEull, tk, "GET_IS_TASK_ACTIVE") ? tk.return_bool(0) : -1;
        const int32_t frame = nat(0x030EFF3E882056A7ull, fc, "GET_FRAME_COUNT") ? fc.return_i32(0) : -1;
        const char* sk = g->skate == SkateState::active ? "active" : g->skate == SkateState::activating ? "activating" : "off";
        const char* st = g->out.state_utf8;
        const bool riding = g->skate == SkateState::active;
        // the fall guard's grounded rule ("...Ground", not a wipeout / bail); false when not riding
        const bool grounded = riding && std::strstr(st, "Ground") && !std::strstr(st, "Wipeout") && !std::strstr(st, "Bail");
        const bail::St& bl = bail::B();
        auto tf = [](bool v) { return v ? "true" : "false"; };
        std::snprintf(
            b, sizeof(b),
            "{\"ok\":true,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"heading\":%.4f,\"skate\":\"%s\",\"runtime_live\":%s,"
            "\"out_state\":\"%s\",\"skate_state\":\"%s\",\"speed\":%.3f,\"gun_mode\":%s,\"aiming\":%s,\"weapon\":\"0x%08X\","
            "\"clip\":%d,\"clip_max\":%d,\"shots\":%u,\"reloading\":%s,\"camera_yield\":%s,\"quick_page\":%d,"
            "\"card_page\":%d,\"ped_aiming\":%d,\"gun_task_0x152\":%d,\"frame\":%d,\"ticks\":%llu,\"pad_ms_left\":%d,"
            "\"life_phase\":\"%s\",\"possession\":\"%s\",\"off_board\":%s,\"grounded\":%s,\"frozen\":%s,"
            "\"collision_disabled\":%s,\"held\":%s,\"release_bad\":%s,\"teleporting\":%s,\"bail_active\":%s,"
            "\"bails_skate\":%u,\"bails_vehicle\":%u,\"bail_handoffs\":%u,\"last_bail_state\":\"%s\"}",
            at.x, at.y, at.z, heading_rad(ped), sk, tf(g->run.live()), escape(st).c_str(),
            g->life_have ? skate_state_name(g->life.skate_state) : "",
            riding ? std::sqrt(g->out.velocity.x * g->out.velocity.x + g->out.velocity.y * g->out.velocity.y) : 0.0f,
            tf(camera::g_gun.load()), tf(gun::aiming), gun::weapon, gun::clip, gun::clip_max, gun::shots,
            tf(gun::reloading()), tf(camera::g_yield.load()), quickmenu::page(), pad_menu::page(), ped_aim, task, frame,
            static_cast<unsigned long long>(g->ticks), testbridge::pad_ms_left(),
            g->life_have ? life_phase_name(g->life.phase) : "", g->life_have ? possession_name(g->life.board_possession) : "",
            tf(life_off_board()), tf(grounded), tf(frozen(ped)), tf(coll_disabled(ped)), tf(g->hold.held),
            tf(g->hold.rel_bad), tf(skate_ui::park_busy()), tf(bail::active()), bl.skate_bails, bl.veh_bails, bl.count,
            escape(bl.ep_state).c_str());
        return b;
    }
    return err("unknown cmd '" + cmd +
               "' (ping, mark, pad, pad_clear, state, native, teleport, rails_nearest, skate)");
}

// ---------------------------------------------------------------------------------------------------------------
// A screen of the game (or of a mod) has the buttons: shop, tattoo and hair page, wardrobe, mirror, RaceMenu, map, pause.
// They all bring a camera of their own, and the game's menus are in its list of screens. No skate key counts meanwhile,
// nor until the buttons that closed it are up again. Riding, falling and the mod's own editor have cameras too: not then.
// ---------------------------------------------------------------------------------------------------------------
namespace ui_gate {
bool g_open = false;
bool open() { return g_open; }

void tick(const SvPad& pad, bool ours, ULONGLONG now) {
    static ULONGLONG ours_at = 0, last = 0;
    static const char* was = nullptr;
    if (ours) ours_at = now;
    const char* why = nullptr;
    if (!ours && (!ours_at || now - ours_at > 1500)) {  // our own camera eases back to Leonida's first
        auto says = [](uint64_t h, const char* n, bool failed) { vise::NativeCall c; return nat(h, c, n) ? c.return_bool(0) : failed; };
        why = gates::menu_up();
        if (why && react::speed(player_ped()) > 1.5f) why = nullptr;  // she walks about: no menu has her
        if (!why && says(0x5729033625EDA6F2ull, "_IS_CUTSCENE_PLAYING", false)) why = "a scene";
        // the idle camera, while she only stands there, is no screen
        if (!why && !says(0xB7CB1BED799F158Eull, "IS_GAMEPLAY_CAM_RENDERING", true) && !says(0xCE552407408387F8ull, "IS_CINEMATIC_CAM_RENDERING", false)) why = "a screen with its own camera";
    }
    if (why) last = now;
    const bool idle = !pad.buttons && pad.left_trigger < 60 && pad.right_trigger < 60;
    const bool is = why || (g_open && !ours && (!idle || now - last < 250));
    if (why && why != was) LOGI("keys: %s is open: no skate keys", why);
    if (g_open && !is) LOGI("keys: it is closed: the skate keys work again");
    was = is ? (why ? why : was) : nullptr;
    if (is != g_open && g->host) vise::Host(g->host).emit_event("skate.screen", is ? "{\"open\":true}" : "{\"open\":false}", VISE_EVENT_EMIT_DEFERRED);
    g_open = is;
}
}  // namespace ui_gate

// ---------------------------------------------------------------------------------------------------------------
// Walking as Leonida walks, with the board (carry_core.hpp). Skate only runs while she is on the board, or without her
// ("ghost") while the board she dropped or threw rolls.
// ---------------------------------------------------------------------------------------------------------------
namespace walk {
using carry::Do;
using carry::Where;
constexpr uint32_t kBlocked[] = {joaat("INPUT_ATTACK"), joaat("INPUT_AIM"), joaat("INPUT_AIM_IN_AIR")};
constexpr uint32_t kEnter = joaat("INPUT_ENTER"), kJump = joaat("INPUT_JUMP");
constexpr uint32_t kMelee[] = {joaat("INPUT_MELEE_ATTACK"), joaat("INPUT_MELEE_ATTACK_HOLD_ON"), joaat("INPUT_MELEE_ATTACK_LIGHT"),
                               joaat("INPUT_MELEE_ATTACK_HEAVY"), joaat("INPUT_MELEE_BLOCK"), joaat("INPUT_MELEE_GRAPPLE")};
constexpr float kReachM = 3.0f, kLeaveM = 30.0f, kCarM = 5.0f;

struct Clip {
    const char *dict, *clip;
    bool walks;             // upper body only, she keeps moving
    ULONGLONG let_go_ms;    // the board leaves the hand
};
constexpr Clip kPutDown[2] = {{"gameplay@interaction_prop@pickup@med_duffle@default@stand@lh@ground", "base", false, 350},
                              {"gameplay@interaction_prop@pickup@med_duffle@default@stand@rh@ground", "base", false, 350}};  // hold::Side
// Only when Skate's own move can't be shown (pose::can_play_skate). Leonida has the throw for the right hand alone: the left
// arm is swung by hold_core.hpp.
// Kicking someone who lies on the ground: she stamps on the board's tail with it (the user's idea).
constexpr Clip kKick{"gameplay@melee@unarmed@noncombat", "att_ground_d2_kick_stomp_v1", false, 420};
// Leonida's own duffle bag from the left hand into the right one. By the clip's tags the bag changes hands at 0.47 s and the
// move may be cut from 1.0 s on: the board, which needs a moment to get there, leaves the left hand a little earlier.
constexpr Clip kToRight{"gameplay@interaction_prop@carry@med_duffle@default@lh", "trans_to_def_rh", true, 400};
constexpr ULONGLONG kAskWeaponMs = 100;                     // Leonida takes about half a second to have the weapon in her hand
constexpr ULONGLONG kSwapMs = 650, kSwapLatestMs = 1600;    // the weapon's board takes over from this one
constexpr Clip kThrow{"gameplay@sports@flyingdisc@proto@shots@quick_shots@med", "shot_fwd_0", true, 150};

struct In {
    SvPad pad{};
    bool menus = false;         // the pad belongs to a menu
    bool screen = false;        // a screen of the game's or her phone has the buttons
    bool on_board_now = false;  // this start goes on the board (the park editor's end)
    bool ride_ok = false;       // nothing else owns the ride: she may step off to Leonida
};

struct St {
    Where where = Where::off;
    vise::NativeHandle ped{};
    carry::Buttons keys;
    carry::Mount mount;
    carry::Dismount off;
    bool y_held = false;  // the Triangle that started the ride is still down
    // asked for, waiting for the runtime and the ground under her
    Do want = Do::nothing;
    ULONGLONG asked = 0;
    bool resampled = false;
    // Skate without her
    bool ghost = false, active = false, let_go = false, pulsing = false;
    ULONGLONG ghost_since = 0, let_go_at = 0;
    float shoot = 0;  // m/s the board keeps for a moment after it shot out from under her
    bool skate_move = false;  // her upper body does Skate's own drop or throw
    ULONGLONG gone_at = 0;    // the board left her hand
    carry::Pulse pulse;
    carry::Ease ease;
    SvOutput out{};
    // a stock clip that is playing
    const Clip* clip = nullptr;
    ULONGLONG clip_end = 0, next_dicts = 0;
    bool item = false;           // food, a drink or the like in her hands
    bool from_hand = false;      // a mount runs, the board still in her hand
    ULONGLONG wrong_since = 0;   // Skate began on the board since then
    ULONGLONG moving_since = 0;  // Leonida walks her since then; 0 = she stands
    bool stick = false;          // the player pushes the left stick
    // the car she wants to get into
    vise::NativeHandle car{};
    ULONGLONG car_due = 0;
    int side = hold::left;       // the hand with the board: left for a regular stance, right for goofy
    ULONGLONG swing_at = 0;      // the left arm throws since
    hold::Busy busy;             // she needs her hands: the board is up under her arm
    bool full = false;           // something else is in her hands
    ULONGLONG next_full = 0;
    carry::Target target;        // LT: Leonida targets people, the board stays in her hand
    ULONGLONG next_target = 0;
    int targets = -1;
    bool tucked = false;
    jump::Jump jump;
    ULONGLONG air_board = 0;     // on the board in the air since: it still comes from her hand
    bool jump_drawn = false;     // one more tick to see what the game made of the take-off
    // Stepping on: Skate gets ready without her, faster than real time, while Leonida still walks or runs her
    bool ready_up = false, no_ready_up = false;
    int missed = 0;
    ULONGLONG ready_since = 0;
    uint64_t sim = 0, sim_off = 0;  // Skate's own clock, ms; its lead over ours once she is with Skate
    float go_on = 0;                // the speed she had, m/s: back on it once she is on the board
    ULONGLONG go_on_since = 0;
    // a board that lies somewhere
    bool fell = false;           // she fell off it: it rolls on until it lies still
    fetch::Rest rest;
    ULONGLONG pull_at = 0;       // force pull: her arm goes up, then the board comes
    ULONGLONG caught_at = 0;     // it came: the hand comes down in a moment
    float aim[3] = {0, 1, 0};
    ULONGLONG kick_at = 0;       // kicked up: it leaves the ground then
    ULONGLONG grab_at = 0;       // picked up as a weapon: her hand has it then
    fetch::Lock lock;            // her jump ends on the board
    ULONGLONG lock_from = 0;
    vise::Vec3 was_at{}, rolls{};  // where it was a tick ago, and how it rolls, m/s
    ULONGLONG was_t = 0;
    ULONGLONG passed_on = 0;  // Triangle was held for something else: the game gets it as a fresh press
    // Put down where she dropped it as a weapon (skateboard_melee): it stays there until she takes it, whatever she does meanwhile.
    bool laid = false;
    vise::Vec3 spot{};
    float spot_heading = 0;
    ULONGLONG settled_at = 0;  // Skate's board lies still by then: from here on it is the one that is drawn
    // The board is in her inventory: she carries it whenever she can, until the player swaps it out or it leaves her.
    bool kept = false;           // hers, but not to be seen now (a car, a mission, dead): it comes back by itself
    bool kept_mission = false;   // ... once the mission is over
    ULONGLONG free_since = 0;    // nothing is in its way since then
    bool wields = false;         // she holds it as a weapon (skateboard_melee): Triangle is the board's then, too
    bool armed = false;          // a gun or the like is in her hands
    bool script = false;         // the weapon's script is there: it has said something
    bool rt_was = false, rt_draws = false;  // RT is down; it was the press that made the board the weapon
    ULONGLONG over_at = 0;       // the board goes over into her right hand, to be the weapon there, since then
    bool over_asked = false, over_right = false;  // the weapon's script was told; the board is in the right hand
    ULONGLONG over_held = 0;     // the weapon is in her hand since then
    bool y_gta = false;          // this Triangle, held, is the game's until it is let go
};
St& S() {
    static St s;
    return s;
}

bool enabled() {
    static const bool on = ini_num(g->ini_path, "gta_walk", 1) != 0;
    return on && g->run.enter;
}
bool ghost() { return S().ghost; }
bool stays() { return S().laid && S().where != Where::hand && S().where != Where::ride; }

// Skate 3's jump: its own numbers from the user's converted data. At init, the file is read once.
struct JumpCfg {
    bool on = false, slow = true;  // slow: Leonida's jump animation stretched over the longer way through the air
    jump::Settings s;
};
JumpCfg g_jump;
void jump_init(const std::wstring& ini, const std::wstring& data_root) {
    g_jump.on = ini_num(ini, "skate_jump", 1) != 0;
    g_jump.slow = ini_num(ini, "skate_jump_stretch", 1) != 0;
    if (!g_jump.on) return LOGI("walk: jumping is GTA's own (skate_jump=0)");
    std::string text;
    FILE* f = nullptr;
    if (!data_root.empty() && _wfopen_s(&f, (data_root + L"\\private\\stock\\skater-collections.json").c_str(), L"rb") == 0 && f) {
        std::fseek(f, 0, SEEK_END);
        const long len = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (len > 0 && len < 256 * 1024 * 1024) {
            text.resize(static_cast<size_t>(len));
            text.resize(std::fread(text.data(), 1, text.size(), f));
        }
        std::fclose(f);
    }
    g_jump.s = jump::read(text);
    if (const float h = static_cast<float>(ini_num(ini, "skate_jump_height", 0)); h > 0.1f) g_jump.s.height = std::min(h, 5.0f);
    LOGI("walk: Skate 3's jump with the board in hand: %.2f m high, %.2f of the running speed (%s)", g_jump.s.height,
         g_jump.s.speed_scalar, g_jump.s.from_skate ? "from Skate's data" : "Skate's data not read: built-in values");
}
bool g_mission = false;       // one is running
bool g_stowed = false;        // the ride or the walk ends because she drew a weapon or a mission started, not by the player's word
bool g_stowed_mission = false;
bool carrying() { return S().where == Where::hand || S().where == Where::loose; }
bool in_hand() { return S().where == Where::hand && S().want == Do::nothing && !S().pull_at && g->skate == SkateState::off; }
bool jumping() { return S().jump.flying(); }
const SvOutput* board_out() { return S().ghost && S().active && S().let_go ? &S().out : nullptr; }
// Riding session, but the board is somewhere else (dropped on foot, or a fall that Skate plays itself).
bool board_apart() {
    return g->life_have && (g->life.board_possession >= 2 || std::strncmp(g->out.state_utf8, "Wipeout", 7) == 0);
}
bool listener(float& x, float& y, float& z, float& yaw) {
    vise::NativeCall a, b;
    b.push_i32(2);
    if (!nat(0x13D4BE90ACAD1FDAull, a, "GET_FINAL_RENDERED_CAM_COORD") || !nat(0x7A22D9359FD97A42ull, b, "GET_FINAL_RENDERED_CAM_ROT")) return false;
    const vise::Vec3 p = a.return_vec3(0);
    x = p.x, y = p.y, z = p.z, yaw = b.return_vec3(0).z;
    return std::isfinite(x + y + z + yaw);
}

// ---- stock clips: only decoration, a clip that is missing or not loaded yet is left out ----
bool dict(const Clip& c, uint64_t hash, const char* what, bool answer) {
    vise::NativeCall n;
    n.push_u32(joaat(c.dict));
    return nat(hash, n, what) && (!answer || n.return_bool(0));
}
bool loaded(const Clip& c) { return dict(c, 0xFF64BF35D8009017ull, "HAS_ANIM_DICT_LOADED", true); }
void want_clips(ULONGLONG now) {
    St& s = S();
    if (now < s.next_dicts) return;
    s.next_dicts = now + 1000;
    for (const Clip* c : {&kPutDown[0], &kPutDown[1], &kThrow, &kKick, &kToRight})
        if (!loaded(*c) && dict(*c, 0xF280EAF2AC80BB34ull, "DOES_ANIM_DICT_EXIST", true)) dict(*c, 0xCDE06B4B579D5D52ull, "REQUEST_ANIM_DICT", false);
}
void clip_stop() {
    St& s = S();
    if (!s.clip) return;
    vise::NativeCall n;
    n.push_handle(s.ped);
    n.push_u32(joaat(s.clip->dict));
    n.push_u32(joaat(s.clip->clip));
    n.push_f32(0.25f);
    nat(0x2BF15FF56800C95Eull, n, "STOP_ANIM_TASK");
    s.clip = nullptr;
}
bool clip_play(const Clip& c, ULONGLONG now, float heading = NAN) {
    St& s = S();
    clip_stop();
    if (!loaded(c)) {
        LOGI("walk: clip '%s' not loaded: without it", c.clip);
        return false;
    }
    alignas(16) uint8_t p[0x90] = {};  // ScriptedAnimParams of 1.0.2.1
    auto put = [&](size_t at, auto v) { std::memcpy(p + at, &v, sizeof(v)); };
    put(0x08, joaat(c.dict));
    put(0x0C, joaat(c.clip));
    put(0x14, 1.0f), put(0x18, 1.0f);    // rate, weight
    put(0x20, 0.15f), put(0x24, 0.25f);  // blend in / out, seconds
    put(0x28, int32_t(-1));              // the whole clip
    put(0x50, -1.0f);
    if (c.walks) {
        put(0x38, uint64_t((1u << 4) | (1u << 5)));  // upper body, beside the walking
        put(0x40, uint64_t(1));
    } else {
        const vise::Vec3 at = coords(s.ped);
        put(0x40, uint64_t(0x8010));  // played once at a place, as the medics' kneel in Help Me
        put(0x58, at.x), put(0x5C, at.y), put(0x60, at.z);
        put(0x70, (std::isfinite(heading) ? heading : heading_rad(s.ped)) * kRadToDeg);
    }
    vise::NativeCall n;
    n.push_handle(s.ped);
    n.push_u64(reinterpret_cast<uint64_t>(p));
    if (!nat(0xB818030E885E113Aull, n, "PLAY_ENTITY_SCRIPTED_ANIM")) return false;
    s.clip = &c;
    s.clip_end = now + c.let_go_ms + 600;
    LOGI("walk: clip '%s'", c.clip);
    return true;
}

// ---- the board without her ----
void ghost_stop(const char* why) {
    St& s = S();
    if (!s.ghost) return;
    s.ghost = s.active = s.let_go = s.ready_up = false;
    s.wrong_since = 0;
    board::set_offset(0, 0, 0);
    Runtime& r = g->run;
    uint32_t ok = 0;
    auto f = [&] { ok = r.deactivate(r.rt); };
    if (r.live() && !guarded(f)) runtime_fault("sv_deactivate");
    LOGI("walk: Skate lets the board go (%s) -> %u", why, ok);
}

void hold_weapon(uint32_t w) {
    vise::NativeCall u;
    u.push_handle(S().ped);
    u.push_u32(w);
    u.push_bool(true);
    u.push_i32(0);
    u.push_bool(false);
    u.push_bool(false);
    u.push_i32(0);
    nat(0xAB6883F352096D4Dull, u, "SET_CURRENT_PED_WEAPON");
}

int board_side() { return camera::g_goofy.load() != 0 ? hold::right : hold::left; }

// What she does with her hands, by the game's own word [static: all three read handlers check the ped themselves].
bool uses_item(const vise::NativeHandle& ped) {
    vise::NativeCall c;
    c.push_handle(ped);
    c.push_i32(0);
    return (nat(0x0742F4121381B7F0ull, c, "IS_PED_RUNNING_TASK_ITEM_INTERACTION") && c.return_bool(0)) ||
           ent_bool(0x2F6EB4591092CCC0ull, ped, "_IS_PED_USING_HAND_ITEM");
}
// Anything in her hands that isn't the board: a can the two above don't know (run of 2026-12-25 07:11), a bag, a box.
bool carries(const vise::NativeHandle& ped) {
    if (uses_item(ped)) return true;
    vise::NativeCall c;
    c.push_handle(ped);
    if (!nat(0x4B9A8E71926063E3ull, c, "_GET_CURRENTLY_HELD_ENTITY")) return false;
    const vise::NativeHandle h = c.return_handle(0);
    return h.valid() && !board::owns_entity(h);
}
bool on_phone(const vise::NativeHandle& ped) {
    return ent_bool(0x7D0DA88AD501AD08ull, ped, "IS_PED_RUNNING_MOBILE_PHONE_TASK") || ent_bool(0x7030AF245D52AA90ull, ped, "_IS_PED_MOBILE_PHONE_ACTIVE");
}

// The board takes that hand; the gun stays away until she draws it again.
void sheathe(const char* why) {
    St& s = S();
    vise::NativeCall c;
    c.push_handle(s.ped);
    if (const uint32_t w = nat(gun::HELD_WEAPON, c, "GET_SELECTED_PED_WEAPON") ? c.return_u32(0) : 0; w && w != stow::kUnarmed && !uses_item(s.ped)) {
        hold_weapon(stow::kUnarmed);
        LOGI("walk: weapon 0x%08X put away for %s", w, why);
    }
}

void to_hand(const char* why, fetch::Way fly, bool keep_gun = false) {
    St& s = S();
    s.kept = s.kept_mission = s.armed = false, g_stowed = g_stowed_mission = false;
    s.fell = s.laid = false, s.pull_at = s.kick_at = s.grab_at = 0, s.lock = {};
    if (fly != fetch::Way::pull) s.caught_at = 0;
    s.side = board_side();
    s.tucked = false;  // board::carry puts it in the hand
    s.over_at = 0;
    if (s.clip == &kToRight) clip_stop();
    ghost_stop(why);
    if (s.where == Where::off || s.where == Where::ride) s.keys.reset();
    s.where = Where::hand;
    s.want = Do::nothing;
    s.mount.cancel();
    s.off.reset();
    s.ped = player_ped();
    if (!keep_gun) sheathe("the board");
    board::carry(s.side, fly);
    LOGI("walk: board under her %s arm, GTA's own walking (%s)", s.side == hold::right ? "right" : "left", why);
}

void put_away(const char* why, bool kept = false) {
    St& s = S();
    s.kept = kept, s.kept_mission = kept && g_stowed_mission, s.free_since = 0;
    s.y_gta = s.armed = false, g_stowed = g_stowed_mission = false;
    ghost_stop(why);
    if (!s.over_asked || (s.clip != &kToRight && s.clip != &kPutDown[hold::right])) clip_stop();  // those run on: her arm still comes down with the weapon
    s.over_at = 0;
    board::on_put_away(why);
    s.laid = false;
    s.where = Where::off;
    s.want = Do::nothing;
    LOGI("walk: board put away (%s)%s", why, kept ? ": still hers, she carries it again afterwards" : "");
}

void to_hand(const char* why, bool fly) { to_hand(why, fly ? fetch::Way::glide : fetch::Way::none); }

bool ride_from_air(float feet, float ground, ULONGLONG now);

// From the left hand into the right one, as Leonida hands over a duffle bag, and there it becomes the weapon. false = without
// it: goofy has it on the right already, or she is busy with something else.
bool over_begin(ULONGLONG now, bool drawn = false) {
    St& s = S();
    const vise::NativeHandle ped = player_ped();
    if (s.side != hold::left || s.tucked || s.clip || s.swing_at || s.item || (s.armed && !drawn) || s.jump.flying() || react::is_ragdoll(ped) || react::getting_up(ped) ||
        ent_bool(0xB74019DCAC1734B0ull, ped, "IS_PED_CLIMBING") || ent_bool(0x0A8CF4A1EE838F2Eull, ped, "IS_PED_VAULTING") ||
        ent_bool(0x0E3B205C046D5EFDull, ped, "IS_PED_FALLING") || ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING"))
        return false;
    if (!clip_play(kToRight, now)) return false;
    s.over_at = now, s.over_asked = s.over_right = false, s.over_held = 0;
    LOGI("walk: the board goes over into her right hand");
    return true;
}
// true = still at it: no other button of the board counts meanwhile.
bool over_tick(ULONGLONG now) {
    St& s = S();
    if (!s.over_at) return false;
    const ULONGLONG t = now - s.over_at;
    if (s.where != Where::hand || s.want != Do::nothing || bail::active() || react::is_ragdoll(s.ped)) {
        const bool asked = s.over_asked;
        if (s.clip == &kToRight) clip_stop();
        s.over_at = 0;
        LOGI("walk: the board's way into her right hand ends early");
        if (asked && s.where == Where::hand) return put_away("she takes it as a weapon"), true;
        if (s.where == Where::hand && !bail::active()) to_hand("not a weapon after all", false);
        return false;
    }
    if (!s.over_right && t >= kToRight.let_go_ms) {
        s.over_right = true, s.side = hold::right;
        board::carry(s.side, fetch::Way::glide);
    }
    if (s.over_asked && s.wields && !s.over_held) s.over_held = now;
    if (s.over_right && s.over_asked && ((s.over_held && now - s.over_held >= 100 && t >= kSwapMs) || t >= kSwapLatestMs)) {
        LOGI("walk: %llu ms after the button; the weapon was in her hand %lld ms after it", t,
             s.over_held ? static_cast<long long>(s.over_held - s.over_at) : -1ll);
        s.keys.reset();
        put_away("she takes it as a weapon");
        s.over_asked = false;
        return true;
    }
    controls::disable(kBlocked, std::size(kBlocked)), controls::disable(kMelee, std::size(kMelee)), controls::disable(&kEnter, 1);
    return true;
}

// Where the board is, how it rolls and whether she could land on it.
bool lying(vise::Vec3& at, float& up_z) {
    St& s = S();
    return (s.where == Where::loose || s.where == Where::left) && (!s.ghost || s.let_go) && !s.pull_at && !s.kick_at && !s.grab_at && board::where(at, &up_z);
}
// It lies at her feet: she takes it off the ground with her right hand and it is the weapon there. The board flies into
// the hand; from then on it is the second half of the way from the left hand to the right one (over_tick).
const char* grab(bool busy, ULONGLONG now) {
    St& s = S();
    const vise::NativeHandle ped = player_ped();
    vise::Vec3 bp{};
    float up = 0;
    if (!s.script) return "no weapon script";
    if (s.want != Do::nothing || s.lock.ok || s.jump.flying() || !lying(bp, up)) return "it does not lie there";
    if (busy || ui_gate::open() || bail::active() || blocked(ped) || react::is_ragdoll(ped) || react::getting_up(ped) || s.item) return "she is busy";
    const vise::Vec3 me = coords(ped);
    if (!(std::hypot(bp.x - me.x, bp.y - me.y, bp.z - me.z) < kReachM)) return "too far from her";
    const float d = std::hypot(bp.x - me.x, bp.y - me.y);
    const bool bends = !(react::speed(ped) > 2.2f) && clip_play(kPutDown[hold::right], now, d > 0.25f ? std::atan2(-(bp.x - me.x), bp.y - me.y) : NAN);
    s.grab_at = now + (bends ? kPutDown[hold::right].let_go_ms : 0);
    LOGI("walk: she picks the board up as a weapon%s", bends ? "" : " in passing");
    return nullptr;
}
void grab_tick(ULONGLONG now) {
    St& s = S();
    if (!s.grab_at) return;
    if (bail::active() || react::is_ragdoll(player_ped()) || s.where == Where::hand || s.where == Where::ride) return s.grab_at = 0, void();
    if (now < s.grab_at) return;
    to_hand("picked up as a weapon", fetch::Way::none, true);
    s.side = hold::right;
    board::carry(s.side, fetch::Way::glide);
    s.over_at = now - kToRight.let_go_ms, s.over_right = true, s.over_asked = false, s.over_held = 0;
}

void watch_board(ULONGLONG now) {
    St& s = S();
    vise::Vec3 at{};
    float up = 0;
    if (!lying(at, up)) return s.was_t = 0, void();
    if (s.was_t && now > s.was_t) {
        const float k = 1000.0f / static_cast<float>(now - s.was_t);
        const vise::Vec3 v{(at.x - s.was_at.x) * k, (at.y - s.was_at.y) * k, (at.z - s.was_at.z) * k};
        s.rolls = std::hypot(v.x, v.y, v.z) < 15.0f ? vise::Vec3{s.rolls.x + (v.x - s.rolls.x) * .4f, s.rolls.y + (v.y - s.rolls.y) * .4f, 0} : vise::Vec3{};
    } else {
        s.rolls = {};
    }
    s.was_at = at, s.was_t = now;
}
// Skate 3: running at the board and jumping, she lands on it.
bool lock_on(const vise::NativeHandle& ped, const jump::Vec& v, ULONGLONG now, jump::Vec& out) {
    static const bool on = ini_num(g->ini_path, "jump_to_board", 1) != 0;
    St& s = S();
    vise::Vec3 bp{};
    float up = 0;
    if (!on || !g->run.live() || bail::active() || !lying(bp, up)) return false;
    const vise::Vec3 at = coords(ped);
    const fetch::Lock l = fetch::lock({at.x, at.y, at.z - g->cfg.ped_z_offset}, {v.x, v.y, v.z}, {bp.x, bp.y, bp.z}, {s.rolls.x, s.rolls.y, 0}, up);
    LOGI("walk: jump at the board, %.1f m away: %s (%.2f s, her take-off would change by %.1f m/s, board %.2f upright, rolls %.1f m/s)",
         std::hypot(bp.x - at.x, bp.y - at.y), l.ok ? "she lands on it" : "out of reach", l.s, l.off, up, std::hypot(s.rolls.x, s.rolls.y));
    if (!l.ok) return false;
    s.lock = l, s.lock_from = now;
    s.jump.steer({l.v.x, l.v.y, l.v.z}, out);
    return true;
}
// On the way down: Skate gets her with the board under her feet.
void lock_tick(ULONGLONG now) {
    St& s = S();
    if (!s.lock.ok) return;
    if (!s.jump.flying() || g->skate != SkateState::off || s.where == Where::hand || s.where == Where::off) return s.lock = {}, void();
    const float left = s.lock.s - static_cast<float>(now - s.lock_from) * 0.001f;
    if (left < 0.34f && s.ghost) {  // Skate needs a moment to be free again
        ghost_stop("she jumps onto it");
        board::on_stop("she jumps onto it");
        s.where = Where::left, s.fell = false;
    }
    if (left > 0.21f || s.ghost) return;
    const vise::Vec3 at = coords(s.ped = player_ped());
    float ground = NAN;
    const float feet = at.z - g->cfg.ped_z_offset;
    if (!ground_probe(at.x, at.y, at.z + 0.5f, ground, nullptr) || !ride_from_air(feet, std::min(ground, feet), now)) {
        if (left < -0.1f) LOGW("walk: Skate did not take her in time"), s.lock = {};
        return;
    }
    s.lock = {}, s.fell = false;
    s.where = Where::ride;
    s.want = Do::nothing;
    clip_stop();
    s.y_held = false, s.off.reset(), s.mount.cancel(), s.jump = {};
    s.sim_off = 0, s.go_on = 0;
    skel::slow_end(130);
}

// Her jump with the board in hand goes through the air as Skate 3's; the jump itself, vaults and ledges are Leonida's.
constexpr float kGtaAirMs = 480.0f;  // Leonida's own jump, measured from the take-off to the end of its task
void jump_tick(ULONGLONG now) {
    St& s = S();
    if (!g_jump.on) return;
    watch_board(now);
    vise::Vec3 bp{};
    float up_z = 0;
    const vise::Vec3 me = coords(player_ped());
    const bool near_ = s.lock.ok || (lying(bp, up_z) && std::hypot(bp.x - me.x, bp.y - me.y) < 9.0f);
    if ((s.where != Where::hand && !near_) || g->skate != SkateState::off) {
        s.jump = {};
        s.jump_drawn = false;
        skel::slow_end(130);
        return;
    }
    const vise::NativeHandle ped = player_ped();
    jump::In in;
    in.jumping = ent_bool(0xFF5F4068312543A6ull, ped, "IS_PED_JUMPING");
    in.climbing = (in.jumping || s.jump.flying()) && (ent_bool(0xB74019DCAC1734B0ull, ped, "IS_PED_CLIMBING") ||
                  ent_bool(0x0A8CF4A1EE838F2Eull, ped, "IS_PED_VAULTING") || react::is_ragdoll(ped));
    const vise::Vec3 v = react::velocity(ped), at = coords(ped);
    in.v = {v.x, v.y, v.z};
    in.z = at.z;
    in.dt = std::clamp(g->last_frame_dt, 0.004f, 0.1f);
    if (std::exchange(s.jump_drawn, false))
        LOGI("walk: jump, one tick on: her velocity is (%.2f, %.2f, %.2f)", v.x, v.y, v.z);
    const bool flew = s.jump.flying();
    jump::Vec out;
    const bool give = s.jump.tick(in, g_jump.s, now, out);
    if (give && !flew && s.where != Where::hand && !lock_on(ped, s.jump.set, now, out)) return s.jump.give_up();  // Leonida's own jump
    if (give) {
        const bool ok = react::set_velocity(ped, {out.x, out.y, out.z});
        if (!flew) {
            const float rate = std::clamp(kGtaAirMs * 0.001f / s.jump.air_s(), 0.4f, 1.0f);
            if (g_jump.slow) skel::slow_begin(now, rate);
            s.jump_drawn = true;
            LOGI("walk: jump: GTA's take-off (%.2f, %.2f, %.2f) after %llu ms, Skate's (%.2f, %.2f, %.2f) -> %d, %.2f s in the air, "
                 "animation at %.2f", v.x, v.y, v.z, now - s.jump.since, out.x, out.y, s.jump.up, ok ? 1 : 0, s.jump.air_s(), g_jump.slow ? rate : 1.0f);
        }
    }
    if (s.jump.ended) {
        skel::slow_end(s.jump.over == jump::Jump::Over::climb ? 90 : 130);
        LOGI("walk: jump over after %llu ms: %.2f m up (%s)", now - s.jump.left, s.jump.top - s.jump.from_z, jump::over_name(s.jump.over));
    }
    lock_tick(now);
}

// In the air for real (her own jump, or a fall), with something below her. `feet` = where the board would be.
bool in_air(const vise::NativeHandle& ped, float& feet, float& ground) {
    const vise::Vec3 at = coords(ped), v = react::velocity(ped);
    feet = at.z - g->cfg.ped_z_offset, ground = NAN;
    if (!ground_probe(at.x, at.y, at.z + 0.5f, ground, nullptr) || feet - ground < 0.35f) return false;
    if (!S().jump.flying() && !(std::fabs(v.z) > 1.5f) && !ent_bool(0x0E3B205C046D5EFDull, ped, "IS_PED_FALLING")) return false;
    return !ent_bool(0xB74019DCAC1734B0ull, ped, "IS_PED_CLIMBING") && !ent_bool(0x0A8CF4A1EE838F2Eull, ped, "IS_PED_VAULTING") &&
           !react::is_ragdoll(ped) && !ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING");
}

// Triangle in the air: straight onto the board, with the way she is flying (skate_tick hands Skate her speed). False =
// not now; asked again next tick, and once she stands it is the ordinary start.
bool ride_from_air(float feet, float ground, ULONGLONG now) {
    St& s = S();
    Runtime& r = g->run;
    SvOutput o{};
    if (!rt_output(o) || o.status != SV_STATUS_READY || !r.ground_at) return false;
    const vise::Vec3 at = coords(s.ped), v = react::velocity(s.ped);
    SvGround gr{};
    gr.size = sizeof(gr);
    const SvVec3 q{at.x, at.y, ground + 0.5f};
    uint32_t got = 0;
    auto f = [&] { got = r.ground_at(r.rt, &q, 2.0f, &gr); };
    if (!guarded(f)) return runtime_fault("sv_ground_at"), false;
    if (!got || std::fabs(gr.height - ground) > 0.6f) return false;
    const float h = heading_rad(s.ped), way = std::atan2(-v.x, v.y);
    if (std::hypot(v.x, v.y) > 1.0f && std::fabs(wrap_pi(way - h)) < 1.05f) g_start_heading = way;
    vise::Vec3 hand{};
    const bool seen = board::where(hand);
    g_start_z_override = feet;
    g_air = {true, {v.x, v.y, s.jump.flying() ? s.jump.last.z - 0.5f * s.jump.lost : v.z}, now};
    start_skating("Triangle in the air", true);
    if (g->skate == SkateState::off) return g_air = {}, false;
    g->life_session = g->run.enter != nullptr;  // stepping off and putting away work as after any other start
    s.air_board = now;
    s.ease.at = 0;
    if (seen) {
        const float from[3] = {hand.x, hand.y, hand.z}, to[3] = {at.x, at.y, feet};
        s.ease.begin(from, to, now);
    }
    LOGI("walk: onto the board in the air, %.2f m above the ground at (%.2f, %.2f, %.2f) m/s", feet - ground, v.x, v.y, g_air.v.z);
    return true;
}

// The arm with the board, every tick (pose::set_hold); Leonida has it back while she needs both hands.
void hold_arm(ULONGLONG now) {
    St& s = S();
    pose::Hold h;
    const bool swinging = s.swing_at && now - s.swing_at < hold::kThrowMs;
    if (!swinging) s.swing_at = 0;
    const bool held = (s.where == Where::hand || (s.ghost && !s.let_go && !s.laid)) && g->skate == SkateState::off;
    if (s.pull_at && s.where != Where::hand && g->skate == SkateState::off) {  // the arm is up, the hand still empty
        h.side = s.side, h.arm = 1.0f, h.aim = true;
        std::memcpy(h.to, s.aim, sizeof(h.to));
        return pose::set_hold(h);
    }
    if (held || (swinging && s.where == Where::loose)) {
        const vise::NativeHandle ped = player_ped();
        const bool busy = react::is_ragdoll(ped) || react::getting_up(ped) || ent_bool(0xB74019DCAC1734B0ull, ped, "IS_PED_CLIMBING") ||
                          ent_bool(0x0A8CF4A1EE838F2Eull, ped, "IS_PED_VAULTING") ||
                          (!s.jump.flying() && ent_bool(0x0E3B205C046D5EFDull, ped, "IS_PED_FALLING")) ||
                          ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING");
        h.side = s.side;
        h.fingers = held ? 1.0f : 0.0f;
        h.arm = busy || s.clip || s.over_at || (s.tucked && s.armed && s.side == hold::right) ? 0.0f : swinging ? 1.0f : 0.85f;
        h.swing_deg = swinging ? hold::throw_swing(now - s.swing_at) : 0.0f;
        if (s.pull_at && !busy) {
            h.arm = 1.0f, h.aim = true;
            h.fingers = s.caught_at ? 1.0f : 0.0f;
            std::memcpy(h.to, s.aim, sizeof(h.to));
        }
        if (s.where == Where::hand && s.want == Do::nothing && !busy && !s.pull_at && !s.over_at && s.side != board_side()) to_hand("the other hand", true);
        static const bool tucks = ini_num(g->ini_path, "carry_tuck", 1) != 0;
        bool up = false;
        if (tucks && s.where == Where::hand && s.want == Do::nothing && !busy && !s.clip && !s.over_at && !swinging && !s.pull_at && !s.jump.flying()) {
            const bool phone = on_phone(ped), item = !phone && carries(ped);
            const bool door = !phone && !item && ent_bool(0xFEFB9B03C69ACE9Aull, ped, "IS_PED_OPENING_DOOR");
            const float low = pose::hands_low(), mps = react::speed(ped);
            up = s.busy.tick(phone || item || door || s.armed, low, mps, now);
            if (up != s.tucked)
                LOGI("walk: board %s (%s; her higher hand hangs %.2f, %.1f m/s)", up ? "up under her arm" : "back in her hand",
                     !up ? "her hands are free" : phone ? "phone" : item ? "something in her hand" : s.armed ? "a weapon" : door ? "a door" : "her hands are up", low, mps);
        } else {
            s.busy.reset();
        }
        if (up != s.tucked) board::tuck(s.tucked = up);
        h.tuck = s.tucked;
        if (s.tucked) h.fingers = 0.0f;
    }
    // Skate's own drop or throw, and the arm's way on after it
    if (s.skate_move && s.ghost && s.active && !s.clip && g->skate == SkateState::off && (!s.let_go || now - s.gone_at < 450)) {
        const vise::NativeHandle ped = player_ped();
        h.skate = !react::is_ragdoll(ped) && !react::getting_up(ped);
        h.skate_side = s.side;
        h.board[0] = s.out.board_position.x, h.board[1] = s.out.board_position.y, h.board[2] = s.out.board_position.z;
    }
    pose::set_hold(h);
}

bool board_stays() {
    static const bool on = ini_num(g->ini_path, "gta_falls_board_stays", 1) != 0;
    return on && enabled() && board::drop_stays();
}
// She fell off (Leonida has her): Skate rolls the board on alone.
void board_rolls_on(const SvOutput& o, bool shoots) {
    St& s = S();
    s.ghost = s.active = s.let_go = s.fell = true;
    s.ready_up = s.pulsing = s.skate_move = false;
    s.rest.reset();
    s.ease.at = 0;
    s.out = o;
    s.shoot = shoots ? std::hypot(o.velocity.x, o.velocity.y) : 0;
    s.ghost_since = GetTickCount64();
    s.where = Where::loose;
    s.want = Do::nothing;
    s.mount.cancel(), s.off.reset(), s.keys.reset();
    s.air_board = 0, s.go_on = 0;
    s.ped = player_ped();
    LOGI("walk: she fell off, the board %s on", shoots ? "shoots" : "rolls");
}

void after_fall() {
    St& s = S();
    vise::Vec3 at{};
    if ((s.where != Where::loose && s.where != Where::left) || !board::where(at)) return to_hand("up again after a fall", true);
    s.ped = player_ped();
    s.keys.reset();
    const vise::Vec3 me = coords(s.ped);
    LOGI("walk: up again after a fall, the board %s %.1f m away", s.ghost ? "rolls" : "lies", std::hypot(at.x - me.x, at.y - me.y));
}

// LT / RT: Skate 3's force pull. Her arm goes up towards it, then the board flies into that hand.
void pull(ULONGLONG now) {
    St& s = S();
    if (s.pull_at) return;
    s.pull_at = now;
    s.side = board_side();
    clip_stop();
    audio_out::force_pull();
    LOGI("walk: force pull: the %s arm goes up", s.side == hold::right ? "right" : "left");
}
void pull_tick(ULONGLONG now) {
    St& s = S();
    if (!s.pull_at) return;
    vise::Vec3 at{};
    const vise::Vec3 me = coords(s.ped);
    if (board::where(at)) {
        const float h = heading_rad(s.ped), dx = at.x - me.x, dy = at.y - me.y;
        s.aim[0] = dx * std::cos(h) + dy * std::sin(h), s.aim[1] = dy * std::cos(h) - dx * std::sin(h), s.aim[2] = at.z - me.z - 0.4f;
    } else if (now - s.pull_at < 50) {
        return to_hand("fetched, it was gone", false);
    }
    if (s.where != Where::hand) {
        if (now - s.pull_at < fetch::kRaiseMs) return;
        const float d = std::hypot(at.x - me.x, at.y - me.y, at.z - me.z);
        const ULONGLONG from = s.pull_at;
        to_hand("force pull", fetch::Way::pull);
        s.pull_at = from;
        LOGI("walk: force pull: %.1f m, %.2f s", d, fetch::pull_seconds(d));
        return;
    }
    if (board::in_flight()) return s.caught_at = 0, void();
    if (!s.caught_at) s.caught_at = now;
    if (now - s.caught_at >= fetch::kSettleMs) s.pull_at = s.caught_at = 0;
}

// Triangle beside it: she stamps on its tail and it jumps into her hand. Too far for that, or running: the hand gets it.
constexpr float kKickM = 1.7f;
void pick(const vise::Vec3& bp, ULONGLONG now) {
    St& s = S();
    static const ULONGLONG let_go = static_cast<ULONGLONG>(std::clamp<double>(ini_num(g->ini_path, "kick_up_ms", static_cast<int>(kKick.let_go_ms)), 0, 1500));
    const vise::Vec3 me = coords(s.ped);
    const float d = std::hypot(bp.x - me.x, bp.y - me.y);
    if (d > kKickM || react::speed(s.ped) > 2.2f || std::fabs(bp.z - (me.z - g->cfg.ped_z_offset)) > 0.7f ||
        !clip_play(kKick, now, d > 0.25f ? std::atan2(-(bp.x - me.x), bp.y - me.y) : NAN))
        return pull(now);
    s.kick_at = now + let_go;
    audio_out::pop(static_cast<uint32_t>(let_go));
    LOGI("walk: kick-up, the board is %.2f m away", d);
}

// The board without her: Skate would let it roll on at the speed it had. Now it loses speed at any slope a board would stop on, and stays
// at a walking pace on steeper ones, so she catches up with it. ini loose_board_slows: 0 = off, more = harder.
bool slow_down() {
    static const auto set = reinterpret_cast<SvSetLooseBoardFn>(GetProcAddress(g->run.mod, "sv_set_loose_board"));
    static const float by = [] {
        const float v = static_cast<float>(std::clamp(ini_num(g->ini_path, "loose_board_slows", 1), 0.0, 5.0));
        if (set) LOGI("walk: a loose board slows down x%.2f (ini loose_board_slows)", v);
        else LOGW("walk: this SkateVRuntime.dll has no sv_set_loose_board: a loose board keeps rolling");
        return v;
    }();
    if (!set || by <= 0) return true;
    auto f = [&] { set(0.8f * by, 0.35f * by); };
    return guarded(f) || (runtime_fault("sv_set_loose_board"), false);
}

// Shot out from under her in a powerslide: Skate's wheels would bite again and take half its speed while it turns straight. Now it keeps
// its speed for that moment, unless it runs into something.
bool shoot_on(ULONGLONG now) {
    St& s = S();
    if (!(s.shoot > 0)) return true;
    static const auto add = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(g->run.mod, "sv_add_velocity"));
    const SvVec3 v = s.out.velocity;
    const float speed = std::hypot(v.x, v.y);
    if (!add || now - s.ghost_since > 700 || !(speed > s.shoot - 1.0f)) return s.shoot = 0, true;
    if (speed >= s.shoot || speed < 0.5f) return true;
    const float by = s.shoot / speed - 1;
    const SvVec3 dv{v.x * by, v.y * by, 0};
    auto f = [&] { add(g->run.rt, &dv, 1u); };
    return guarded(f) || (runtime_fault("sv_add_velocity"), false);
}

// She stepped off somewhere without the board: Skate keeps rolling it, Leonida has her.
void ride_to_loose() {
    St& s = S();
    pose::end_softly();
    g->skate = SkateState::off;
    ride_over("off the board, it rolls on");
    s.ghost = s.active = s.let_go = true;
    s.pulsing = false;
    s.ease.at = 0;
    s.out = g->out;
    s.where = Where::loose;
    s.ped = player_ped();
    s.keys.reset();
    LOGI("walk: she got off without the board: GTA's own walking, the board rolls on");
}

bool loading() {
    SvOutput o{};
    return rt_output(o) && o.status == SV_STATUS_LOADING;
}

// The runtime is free and knows the ground she stands on (else the board would fall through it).
bool ground_ready(ULONGLONG now) {
    St& s = S();
    Runtime& r = g->run;
    SvOutput o{};
    if (!rt_output(o)) return false;
    if (o.status == SV_STATUS_ERROR) return recover_runtime("board asked for"), false;
    if (o.status != SV_STATUS_READY) return false;
    const vise::Vec3 at = s.laid ? vise::Vec3{s.spot.x, s.spot.y, s.spot.z + g->cfg.ped_z_offset} : coords(s.ped);
    const float feet = at.z - g->cfg.ped_z_offset;
    float gz = NAN;
    const bool map = ground_probe(at.x, at.y, at.z + 0.5f, gz, nullptr);
    if (map && feet - gz > 0.5f) g_start_z_override = feet;  // on something the map ground probe doesn't see
    if (r.ground_at && map && feet - gz > 0.5f && s.want == Do::ride && !s.no_ready_up) {
        SvGround up{};
        up.size = sizeof(up);
        const SvVec3 q{at.x, at.y, feet + 0.5f};
        uint32_t got = 0;
        auto f = [&] { got = r.ground_at(r.rt, &q, 1.2f, &up); };
        if (!guarded(f)) return runtime_fault("sv_ground_at"), false;
        if (!got || std::fabs(up.height - feet) > 0.6f) {  // alone, Skate's skater would fall through what she stands on
            LOGI("walk: she stands %.1f m above the ground on something Skate does not have: the plain way", feet - gz);
            s.no_ready_up = true;
        }
    }
    if (!r.ground_at || !map || feet - gz > 0.5f || (now - s.asked > 2500 && !indoors::on())) return true;  // indoors: never without a floor
    SvGround gr{};
    gr.size = sizeof(gr);
    const SvVec3 q{at.x, at.y, gz + 0.5f};
    uint32_t got = 0;
    auto f = [&] { got = r.ground_at(r.rt, &q, 2.0f, &gr); };
    if (!guarded(f)) return runtime_fault("sv_ground_at"), false;
    if (got && std::fabs(gr.height - gz) < 0.6f) return true;
    if (!std::exchange(s.resampled, true)) {
        const vise::Vec3 spot{at.x, at.y, gz};
        if (g->smp.st != SampleState::probing) sample_begin("board asked for", &spot, gz + g->cfg.follow_up);
        fine::force_pass(spot.x, spot.y, spot.z);
        LOGI("walk: Skate has no ground at (%.1f, %.1f, %.1f) yet: sampling first", at.x, at.y, gz);
    }
    return false;
}

// How she gets on: Skate's mount for the way she moves (carry_core.hpp). `mount_gaits=0`: always off a first step.
void moving(float mps, ULONGLONG now) {
    St& s = S();
    if (!(mps > 0.5f)) s.moving_since = 0;
    else if (!s.moving_since) s.moving_since = now;
}
carry::Gait gait_now(float mps, ULONGLONG now) {
    static const bool on = ini_num(g->ini_path, "mount_gaits", 1) != 0;
    const St& s = S();
    return on ? carry::gait(mps, s.moving_since ? now - s.moving_since : 0, s.stick) : carry::Gait::step;
}
void ghost_start(Do how, ULONGLONG now) {
    St& s = S();
    Runtime& r = g->run;
    vise::Vec3 at = coords(s.ped);
    vise::Vec3 v = react::velocity(s.ped);
    float heading = heading_rad(s.ped);
    if (s.laid) {  // Skate's skater puts it down beside her, tail first: she starts where that is the spot
        const carry::Beside b = carry::beside(s.spot_heading, camera::g_goofy.load() != 0);
        at = {s.spot.x + b.x, s.spot.y + b.y, s.spot.z + g->cfg.ped_z_offset}, v = {}, heading = b.heading;
        g_start_z_override = s.spot.z;
    }
    auto ground = [&](const vise::Vec3& p, float& gz) { return ground_probe(p.x, p.y, p.z + 0.5f, gz, nullptr); };
    float gz = at.z - g->cfg.ped_z_offset, z = NAN;
    if (std::isfinite(g_start_z_override)) gz = g_start_z_override;
    else if (ground(at, z)) gz = z;
    g_start_z_override = NAN;
    const float sp = std::hypot(v.x, v.y);
    const bool ride = how == Do::ride;
    carry::Gait gait = ride ? gait_now(sp, now) : carry::Gait::plain;
    if (std::isfinite(sp) && sp > 1.0f) {  // where she will be when it leaves her hand
        const float ux = v.x / sp, uy = v.y / sp;
        const auto clear = [&](float m) {  // from there to her, or from her to there
            const vise::Vec3 to{at.x + ux * m, at.y + uy * m, at.z};
            const vise::Vec3& a = m < 0 ? to : at;
            fall::Vel n{};
            if (ride && bail::ahead(s.ped, {a.x, a.y, gz}, ux, uy, n, std::fabs(m) + 0.5f) != fall::Ahead::clear) return false;
            if (!ground(to, z) || std::fabs(z - gz) >= 0.5f) return false;
            return at = to, gz = z, true;
        };
        const float lead = ride ? carry::head_start(gait, sp) : std::min(sp * 0.3f, 1.5f);
        // no room for a run-up behind her: off a first step, that one needs none
        if (!clear(lead) && lead < 0) gait = carry::Gait::step, clear(carry::head_start(gait, sp));
        if (const float way = std::atan2(-v.x, v.y); ride && std::fabs(wrap_pi(way - heading)) < 1.05f) heading = way;
    }
    SvSpawn spn{};
    spn.size = sizeof(spn);
    spn.position = {at.x, at.y, gz};
    spn.heading_degrees = heading * kRadToDeg;
    spn.aspect_ratio = g->cfg.aspect;
    uint32_t ok = 0;
    auto f = [&] { ok = r.enter(r.rt, &spn); };
    if (!guarded(f)) return runtime_fault("sv_lifecycle_enter");
    LOGI("walk: %s at (%.2f, %.2f, %.2f), %.1f m/s -> %u", ride ? "stepping on" : how == Do::drop ? "drop" : "throw", at.x, at.y, gz, sp, ok);
    if (!ok) return;
    s.ghost = true;
    s.active = s.let_go = s.pulsing = false;
    s.settled_at = 0;
    s.ghost_since = now;
    if (!ride) {
        s.where = Where::loose;
        return;
    }
    s.ready_up = true;  // the board stays in her hand
    s.skate_move = false;
    s.sim = now, s.ready_since = 0;
    s.mount.begin(s.sim, gait);
    LOGI("walk: Skate's mount %s", carry::plan(gait).name);
}

// Her step onto the board begins in Skate: from here on Skate has her. False = she is somewhere else by now.
bool take_over(const SvOutput& o, ULONGLONG now) {
    St& s = S();
    const vise::Vec3 at = coords(s.ped), v = react::velocity(s.ped);
    const SvVec3 p = o.skater_position;
    float feet = 0, ground = 0;
    const float off = std::hypot(p.x - at.x, p.y - at.y);
    if (!(off < 1.4f) || in_air(s.ped, feet, ground)) {
        LOGI("walk: stepping on: she is %.1f m from where Skate expected her: again", off);
        return false;
    }
    transition::begin("start");
    if (!hold_player(true)) return false;
    pose::start_moving(v.x, v.y, v.z);
    s.ghost = s.active = s.let_go = s.ready_up = false;  // Skate goes on, now with her
    s.want = Do::nothing;
    clip_stop();
    g->life_session = true;
    g->spawn_at = {p.x, p.y, p.z};
    g->stale_skips = 0;
    g->old_fall.start();
    g->old_place.start();
    g->skate = SkateState::activating;
    g->skate_since = now;
    board::on_start();
    camera::prepare();
    s.where = Where::ride;
    s.y_held = s.keys.y_was;
    s.off.reset();
    s.sim_off = s.sim - now;
    s.go_on = std::min(std::hypot(v.x, v.y), 6.5f);
    s.go_on_since = 0;
    s.missed = 0, s.from_hand = false;
    LOGI("walk: stepping on: Skate has her %llu ms after the press, %.2f m from where she ran (%.1f m/s)", now - s.asked, off, s.go_on);
    return true;
}

// On the board after a running start: back to the speed she ran at, over a moment.
void go_on(float dt, ULONGLONG now) {
    St& s = S();
    if (!(s.go_on > 0) || !s.go_on_since || g->skate != SkateState::active) return;
    const SvVec3 v = g->out.velocity;
    const float sp = std::hypot(v.x, v.y), more = std::min(s.go_on - sp, 9.0f * dt);
    static auto fn = reinterpret_cast<SvAddVelocityFn>(GetProcAddress(g->run.mod, "sv_add_velocity"));
    if (fn && !(sp > 1.0f) && now - s.go_on_since < 300) return;  // her foot is not on it yet
    if (!fn || now - s.go_on_since > 700 || !(more > 0.05f) || !(sp > 1.0f)) {
        LOGI("walk: rolling at %.1f m/s (she ran at %.1f)", sp, s.go_on);
        s.go_on = 0;
        return;
    }
    const SvVec3 d{v.x / sp * more, v.y / sp * more, 0};
    auto f = [&] { fn(g->run.rt, &d, 1u); };
    if (!guarded(f)) runtime_fault("sv_add_velocity"), s.go_on = 0;
}

// The pad that brings Skate's skater to the gait of this mount.
void lead_pad(SvPad& pad) {
    const carry::Plan& p = carry::plan(S().mount.how);
    pad.left_y = static_cast<int16_t>(p.stick * 32767.0f);
    if (p.sprint) pad.buttons = static_cast<uint16_t>(pad.buttons | kXA);
}

// Every tick, where skate_tick steps the ride.
void ghost_tick(float dt) {
    St& s = S();
    if (!s.ghost) return;
    Runtime& r = g->run;
    const ULONGLONG now = GetTickCount64();
    const auto give_back = [&](const char* why, bool fly) {  // a board that lies for her stays where it lies
        if (!s.laid) return to_hand(why, fly);
        if (s.let_go) board::rest(why);
        ghost_stop(why);
        s.where = Where::left, s.want = Do::nothing;
        LOGW("walk: Skate does not have the board that lies there (%s): it only lies there", why);
    };
    if (!r.live()) return give_back("runtime gone", false);
    bool failed = false;
    SvInput in{};
    in.size = sizeof(in);
    in.dt_seconds = dt;
    in.aspect_ratio = g->cfg.aspect;
    in.pad.connected = 1;
    in.pad.packet = static_cast<uint32_t>(g->ticks);
    if (s.ready_up) {
        in.dt_seconds = std::clamp(dt * carry::plan(s.mount.how).rate, 0.0f, 0.14f);  // the runtime takes 0.15 s at a time
        SvLifecycleState l{};
        carry::Skate v;
        bool hold_on = false;
        if (s.active && life_read(l)) {
            v.standing = l.skate_state == 500u && l.board_possession == 1u;
            v.down = s.out.board_position.z - s.out.skater_position.z < 0.25f;
            const bool begun = s.mount.pressed != 0;  // from the first moment: the throw and the step are what tells the mounts apart
            if (begun) {  // Skate stands ready ahead of her: it waits until she has run there
                const vise::Vec3 at = coords(s.ped), w = react::velocity(s.ped);
                const float gap = std::hypot(w.x, w.y) > 1.0f ? ((s.out.skater_position.x - at.x) * w.x + (s.out.skater_position.y - at.y) * w.y) / std::hypot(w.x, w.y) : 0.0f;
                if (!s.ready_since) s.ready_since = now;
                hold_on = gap > 0.35f && now - s.ready_since < 500;
            }
            if (begun && !hold_on && take_over(s.out, now)) return;
            if (begun && !hold_on) {
                s.no_ready_up = ++s.missed >= 2;
                return ghost_stop("again from where she is");
            }
        }
        if (!hold_on) s.sim += static_cast<uint64_t>(in.dt_seconds * 1000.0f + 0.5f);
        const carry::Mount::Do m = s.mount.tick(v, s.sim);
        if (m == carry::Mount::Do::press) {
            in.pad.buttons = kXY;
            const uint64_t ahead = static_cast<uint64_t>(std::max(0.0f, in.dt_seconds - dt) * 1000.0f + 0.5f);
            in.dt_seconds = std::min(in.dt_seconds, dt);  // from the press on at her own pace
            s.sim -= ahead, s.mount.pressed = std::min<uint64_t>(s.mount.pressed, s.sim);
        }
        if (s.mount.push) lead_pad(in.pad);
        if (hold_on) in.dt_seconds = 0;
        if (now - s.ghost_since > 1500 || m == carry::Mount::Do::failed) {
            LOGW("walk: Skate was not ready to step on after %llu ms: the plain way", now - s.ghost_since);
            s.no_ready_up = true;
            return ghost_stop("not ready");
        }
    } else if (s.active && !s.let_go && !s.settled_at && now >= s.let_go_at) {
        if (!std::exchange(s.pulsing, true)) s.pulse.begin(now);
        const uint8_t v = s.pulse.tick(now, failed);
        (s.want == Do::drop ? in.pad.left_trigger : in.pad.right_trigger) = v;
    }
    if (s.let_go && !s.ready_up && (!slow_down() || !shoot_on(now))) return;
    uint32_t stepped = 0;
    auto f = [&] { stepped = r.step(r.rt, &in); };
    if (!guarded(f)) return runtime_fault("sv_step"), give_back("sv_step faulted", false);
    SvOutput o{};
    if (!rt_output(o)) return;
    if (o.status == SV_STATUS_ERROR) {
        LOGW("runtime error with the board loose: %s", rt_status_text().c_str());
        give_back("runtime error", true);
        return recover_runtime("board loose");
    }
    if (s.fell) {  // until it lies still; Skate may also get up itself and take the board with it
        SvLifecycleState l{};
        const bool back = life_read(l) && (l.board_possession == 1u || l.board_possession == 4u);
        const auto is = o.status != SV_STATUS_ACTIVE || back || std::strncmp(o.state_utf8, "Teleport", 8) == 0
                            ? fetch::Rest::Is::gone : s.rest.tick({o.board_position.x, o.board_position.y, o.board_position.z}, now);
        if (is != fetch::Rest::Is::rolling) {
            const bool still = is == fetch::Rest::Is::still;
            LOGI("walk: the board %s after %llu ms (%s)", still ? "lies still" : "is left where it was", now - s.ghost_since, o.state_utf8);
            ghost_stop(still ? "it lies still" : "Skate wants it back");
            still ? board::rest("it lies still") : board::on_stop("Skate wants it back");
            s.where = Where::left, s.fell = false;
            return;
        }
    }
    if (o.status != SV_STATUS_ACTIVE) {
        if (now - s.ghost_since > 5000) give_back("Skate took too long", false);
        return;
    }
    // Skate takes no buttons in its first moments; until then her arm goes over to how Skate holds the board
    if (!s.active && s.skate_move) s.let_go_at = now + 300;
    if (s.ready_up && !s.active && std::strncmp(o.state_utf8, "Biped", 5) != 0) {  // still the last ride's output, or
        SvLifecycleState l{};  // now and then Skate starts her on the board instead of on foot (its log: "Skate state 100 board 0")
        if (!life_read(l) || l.board_possession != 0u || l.skate_state >= 500u) return;
        if (!s.wrong_since) s.wrong_since = now;
        if (now - s.wrong_since < 60) return;
        LOGI("walk: Skate began on the board (state %s), not on foot: again", skate_state_name(l.skate_state));
        s.no_ready_up = ++s.missed >= 3;
        return ghost_stop("began on the board");
    }
    s.active = true;
    s.out = o;
    if (s.ready_up) return;
    if (failed) return give_back("Skate did not let go of it", false);
    SvLifecycleState st{};
    if (!life_read(st)) return;
    const vise::Vec3 me = coords(s.ped);
    if (!s.let_go) {
        if (st.board_possession == 1u && !s.settled_at) return;
        if (s.laid) {
            if (!s.settled_at) s.settled_at = now + 700;
            if (now < s.settled_at) return;
        }
        s.let_go = true;
        s.gone_at = now;
        s.want = Do::nothing;
        vise::Vec3 h{};
        s.ease.at = 0;
        if (board::where(h)) {
            const float from[3] = {h.x, h.y, h.z}, to[3] = {o.board_position.x, o.board_position.y, o.board_position.z};
            s.ease.begin(from, to, now);
        }
        if (s.laid) LOGI("walk: the board that lies there is Skate's now, %.2f m from the spot, %llu ms after the start",
                         std::hypot(o.board_position.x - s.spot.x, o.board_position.y - s.spot.y), now - s.ghost_since);
        else LOGI("walk: the board left her hand %llu ms after the start", now - s.ghost_since);
    }
    float d[3];
    s.ease.offset(now, d);
    board::set_offset(d[0], d[1], d[2]);
    const float away = std::hypot(o.board_position.x - me.x, o.board_position.y - me.y);
    if (st.board_possession == 3u || away > kLeaveM) {
        ghost_stop("she walked away from it");
        board::on_stop("she walked away from it");
        s.where = Where::left;
        LOGI("walk: the board stays where it lies until LT / RT");
    } else if (o.board_position.z < me.z - 40.0f) {
        to_hand("the board fell out of the world", false);
    }
}

// Triangle held: a car, a door, whatever she stands at. The board stays with her (up under her arm while her hands work).
void triangle_is_gtas(const vise::NativeHandle& ped, ULONGLONG now) {
    St& s = S();
    s.car = dynamic::vehicle_beside(ped, kCarM, 3.0f), s.car_due = now + 450;
    s.passed_on = now, s.y_gta = true;
    if (!s.car.valid()) LOGI("walk: Triangle held: it is the game's until she lets go of it");
}

bool in_the_way(const In& in, const vise::NativeHandle& ped) {
    return blocked(ped) || bail::active() || g->guard.wait || g->hold.held || g->run.start_pending_until || forge::active() || skate_ui::park_busy() ||
           in.menus || audio_out::game_paused();
}

// Hers, but away for a car, a mission or a hospital: under her arm again as soon as she walks. A drawn gun stays drawn.
void carry_again(const In& in, const vise::NativeHandle& ped, ULONGLONG now) {
    St& s = S();
    constexpr ULONGLONG kFreeMs = 700;
    if (s.wields || !s.ped.valid() || !exists(s.ped)) {
        LOGI("walk: the board is not kept any longer (%s)", s.wields ? "she holds it as a weapon" : "that character is gone");
        s.kept = false;
        return;
    }
    if (!same(ped, s.ped) || (s.kept_mission && g_mission) || s.car.valid() || in_the_way(in, ped) || react::is_ragdoll(ped) || react::getting_up(ped) ||
        ent_bool(0xA8DDB87144F9D4D4ull, ped, "IS_PED_GETTING_INTO_A_VEHICLE"))
        return void(s.free_since = 0);
    if (!s.free_since) s.free_since = now;
    if (now - s.free_since >= kFreeMs) to_hand("hers again", fetch::Way::none, true);
}

// She holds the board as a weapon: Triangle gets her onto it all the same. While LT targets it is Leonida's.
void wield_tick(const In& in, const vise::NativeHandle& ped, ULONGLONG now) {
    St& s = S();
    const bool y = (in.pad.buttons & kXY) != 0;
    if (in_the_way(in, ped) || in.screen) return s.keys.reset();
    const bool target = s.target.tick(in.pad.left_trigger, now);
    if (!target && !s.y_gta) controls::disable(&kEnter, 1);
    carry::Keys k;
    k.y = y, k.triggers = false;
    k.busy = target || (in.pad.buttons & kXLShoulder) || s.car.valid();
    const bool press = y && !s.keys.y_was;
    if (!k.busy && press) k.busy = react::is_ragdoll(ped) || react::getting_up(ped);
    Do what = s.keys.tick(k, Where::hand, now);
    float feet = 0, ground = 0, h = NAN;
    if (press && !k.busy && in_air(ped, feet, ground)) what = Do::ride;
    if (what == Do::other) return triangle_is_gtas(ped, now);
    if (what != Do::ride) return;
    const vise::Vec3 me = coords(ped);
    if (ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING") || bail::in_water(ped, me.x, me.y, me.z - g->cfg.ped_z_offset, h))
        return LOGI("walk: not onto the board in the water");
    to_hand("Triangle, from the weapon", fetch::Way::none);
    s.want = Do::ride, s.asked = now, s.resampled = false;
}

void tick(const In& in, uint32_t& r, SvPad& run_pad, ULONGLONG now) {
    St& s = S();
    if (!enabled()) return;
    const bool y = (in.pad.buttons & kXY) != 0;
    if (s.rt_draws) {  // that press only draws it: no fist before the board is there
        if (in.pad.right_trigger > 50) controls::disable(kBlocked, std::size(kBlocked)), controls::disable(kMelee, std::size(kMelee));
        else s.rt_draws = false;
    }
    if (s.passed_on) {  // up first: the game saw the button go down while it was ours
        const ULONGLONG t = now - s.passed_on;
        if (t < 180) controls::feed(kEnter, t < 60 ? 0.0f : 1.0f);
        else s.passed_on = 0;
    }
    if (s.car.valid() && now >= s.car_due) {  // the game's own button should have taken her there by now
        const vise::NativeHandle ped = player_ped(), car = std::exchange(s.car, {});
        if (!blocked(ped) && exists(car) && !ent_bool(0xA8DDB87144F9D4D4ull, ped, "IS_PED_GETTING_INTO_A_VEHICLE")) {
            vise::NativeCall c;
            c.push_handle(ped);
            c.push_handle(car);
            c.push_i32(8000);  // ms
            c.push_i32(-1);    // the driver's seat
            c.push_f32(1.0f);
            c.push_i32(0);
            LOGI("walk: getting into the car -> %d", nat(0xB92F63573DF1AF55ull, c, "TASK_ENTER_VEHICLE") ? 1 : 0);
        }
    }
    if (g->skate != SkateState::off) {  // on the board, or on the way
        s.where = Where::ride, s.laid = false;
        if (s.y_held && !y) s.y_held = false;
        if (s.y_held) run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~kXY);
        if (s.air_board) {
            float d[3];
            s.ease.offset(now, d);
            board::set_offset(d[0], d[1], d[2]);
            if (now - s.air_board > 600) s.air_board = 0, board::set_offset(0, 0, 0);
        }
        if (g->skate != SkateState::active || !g->life_have) return;
        const SvLifecycleState& l = g->life;
        carry::Skate v;
        const bool foot = l.skate_state >= 500u && l.skate_state <= 503u;
        v.riding = l.phase == SV_LIFECYCLE_RIDING && l.board_possession == 0u && !foot && l.skate_state / 100u != 3u && l.skate_state != 702u;
        v.standing = l.skate_state == 500u && l.board_possession == 1u;
        v.apart = l.skate_state == 500u && l.board_possession == 2u;
        v.down = g->out.board_position.z - g->out.skater_position.z < 0.25f;
        const uint64_t skate_now = now + s.sim_off;
        if (l.board_possession == 1u && s.mount.on) {
            s.from_hand = true;
        } else if (std::exchange(s.from_hand, false) && l.board_possession == 0u) {  // it leaves her hand: from where it is seen
            vise::Vec3 h{};
            s.ease.at = 0;
            if (board::where(h)) {
                const float from[3] = {h.x, h.y, h.z}, to[3] = {g->out.board_position.x, g->out.board_position.y, g->out.board_position.z};
                s.ease.begin(from, to, now);
                s.air_board = now;
            }
        }
        const carry::Mount::Do m = s.mount.tick(v, skate_now);
        if (m == carry::Mount::Do::done) {
            LOGI("walk: on the board %llu ms after the start, press %d, %llu ms after it", now - s.asked, s.mount.presses,
                 skate_now - s.mount.pressed);
            s.go_on_since = now;
        }
        if (m == carry::Mount::Do::press || m == carry::Mount::Do::wait) {
            run_pad.buttons = m == carry::Mount::Do::press ? kXY : 0;
            run_pad.left_trigger = run_pad.right_trigger = 0;
            if (s.mount.how != carry::Gait::plain && (!s.mount.pressed || skate_now - s.mount.pressed < carry::Mount::kPressMs)) {
                // straight ahead: Skate's camera stands behind her at a start
                run_pad.left_x = run_pad.left_y = 0;
                run_pad.right_x = run_pad.right_y = 0;
                if (s.mount.push) lead_pad(run_pad);
            }
        }
        const bool over = m == carry::Mount::Do::failed;
        if (over) LOGW("walk: Skate did not take her onto the board (state %s)", skate_state_name(l.skate_state));
        const auto d = s.off.tick(v, in.ride_ok && !s.mount.on && !(r & kRStop) && !bail::active() && !bail::runs_out(now), now);
        if (d == carry::Dismount::Do::loose) ride_to_loose();
        if (d == carry::Dismount::Do::hand || over) {
            pose::end_softly();
            stop_skating("off the board", true);
            to_hand("off the board", true);
        }
        return;
    }
    if (s.where == Where::ride) {  // the ride ended some other way
        if (bail::active() || g->guard.wait || g->run.start_pending_until) return;
        s.where = Where::off;
        s.kept = !(r & kRStart) && (g_stowed || blocked(s.ped)), s.kept_mission = s.kept && g_stowed_mission, s.free_since = 0;
        g_stowed = g_stowed_mission = false;
        s.keys.reset();
        if (s.kept) LOGI("walk: the ride is over, the board is still hers");
    }
    const vise::NativeHandle ped = player_ped();
    if (s.y_gta && !y) s.y_gta = false;
    if (r & kRStart) {
        r &= ~kRStart;
        if (s.where != Where::off && !in.on_board_now) return put_away("start / stop");
        if (bail::active() || g->guard.wait || g->hold.held || skate_ui::park_busy()) return;
        if (const char* why = blocked(ped)) return LOGW("walk: not now: %s", why);
        if (s.where == Where::off) to_hand("start / stop", false);
        if (in.on_board_now) s.want = Do::ride, s.asked = now, s.resampled = false;
    }
    if (s.clip == &kToRight && s.where == Where::off && (now >= s.clip_end || (in.pad.right_trigger > 100 && !s.rt_draws))) clip_stop();  // or she swings it
    if (s.where == Where::off) return s.kept ? carry_again(in, ped, now) : s.wields ? wield_tick(in, ped, now) : void();
    if (s.over_at && (bail::active() || react::is_ragdoll(ped)) && over_tick(now)) return;
    if (bail::active()) return;  // she lies on the ground
    const char* why = blocked(ped);
    if (!why && !same(ped, s.ped)) why = "another character";
    if (!why && (r & (kRStop | kRPark | kRHold))) why = "stop";
    if (!why && (forge::active() || (skate_ui::park_busy() && !g_foot_marker_trip))) why = "the park editor or a teleport";
    if (stays() && blocked(ped)) return;  // in a car, dead: it waits
    if (why) {
        const bool hers = blocked(ped) || !same(ped, s.ped) || g_stowed || !(r & kRStop);  // the player's own stop is the end of it
        return r &= ~kRStop, put_away(why, hers && !(s.over_at && s.over_asked));  // the weapon's script has it then
    }
    if (over_tick(now)) return;
    if (stays() && s.want == Do::nothing && !s.pull_at && !s.kick_at) {  // far from it every button is the game's
        vise::Vec3 b{};
        const vise::Vec3 p = coords(ped);
        if (!board::where(b) || std::hypot(b.x - p.x, b.y - p.y) > kLeaveM) return s.keys.reset();
    }

    want_clips(now);
    if (s.clip && now >= s.clip_end) clip_stop();
    pull_tick(now);
    if (!s.ghost) s.stick = std::hypot(static_cast<float>(in.pad.left_x), static_cast<float>(in.pad.left_y)) > 10000.0f;
    moving(react::speed(ped), now);
    if (s.kick_at && now >= s.kick_at) to_hand("kicked up", fetch::Way::kick);
    if (s.grab_at) {
        grab_tick(now);
        if (s.grab_at || s.over_at) return controls::disable(&kEnter, 1), s.keys.reset();
    }
    if (in.screen && s.want == Do::nothing && !s.pull_at && !s.kick_at) return s.rt_was = true, s.keys.reset();  // every button is that screen's
    vise::Vec3 bp{}, me = coords(ped);
    const bool seen = s.where != Where::hand && board::where(bp);
    const bool within = seen && std::hypot(bp.x - me.x, bp.y - me.y, bp.z - me.z) < kReachM;
    // Something else in her hands: attack, aim and the triggers are for that (drink, throw it), not for the board. With
    // attack blocked the game does not even offer to drink.
    if (now >= s.next_full) {
        s.next_full = now + 100;
        s.item = carries(ped);
        vise::NativeCall c;
        c.push_handle(ped);
        const uint32_t w = nat(gun::HELD_WEAPON, c, "GET_SELECTED_PED_WEAPON") ? c.return_u32(0) : 0;
        s.armed = w && w != stow::kUnarmed && !uses_item(ped);
        const bool full = s.item || s.armed || (s.tucked && s.where == Where::hand);
        if (full != s.full) LOGI("walk: %s", full ? "her hands are full: LT / RT are GTA's, not the board's" : "LT / RT are the board's again");
        s.full = full;
    }
    static const bool x_throws = ini_num(g->ini_path, "walk_throw_lt_x", 1) != 0;  // LT + Square throws; RT is Leonida's with the board in hand
    static const bool lt_gta = ini_num(g->ini_path, "walk_lt_targets", 1) != 0;
    const bool was_target = s.target.on, target = lt_gta && s.target.tick(in.pad.left_trigger, now);
    if (target != was_target) s.next_target = 0, s.targets = -1;
    if (target && now >= s.next_target) {
        s.next_target = now + 50;
        auto says = [](uint64_t h, const char* n) { vise::NativeCall c; c.push_i32(0); return nat(h, c, n) && c.return_bool(0); };
        const int t = says(0xF06CA07CB9FA3991ull, "IS_PLAYER_TARGETTING_ANYTHING") | says(0xF8F71B7DE5AE4019ull, "_IS_PLAYER_INTERACTIVE_FOCUSING") << 1;
        if (t != s.targets) LOGI("walk: LT is GTA's: targeting %d, focus on someone %d (board %s)", t & 1, t >> 1, s.where == Where::hand ? "in her hand" : "out");
        s.targets = t;
    }
    const bool rt_gta = x_throws && lt_gta && s.where == Where::hand;
    // RT, the attack, with nothing else in her hands: the board she carries becomes the weapon. Another weapon, or none, and she carries it again.
    const bool rt = in.pad.right_trigger > 100, rt_pressed = !std::exchange(s.rt_was, rt) && rt;
    if (rt_pressed && rt_gta && s.script && in_hand() && !s.item && !s.armed && !in.menus && !(in.pad.buttons & kXLShoulder) && !s.kick_at && !s.lock.ok &&
        !react::is_ragdoll(ped) && !react::getting_up(ped) && !audio_out::game_paused()) {
        LOGI("walk: RT: the board in her hand becomes the weapon");
        s.rt_draws = true;
        g_weapon_pick = true;
    }
    // "focus" alone is Leonida's closer look with LT, there almost always; only someone she targets has Square for themselves
    const bool nobody = s.target.held && !(s.targets > 0 && (s.targets & 1));
    if (rt_gta && nobody && !s.item && !s.armed) controls::disable(&kJump, 1);  // Square throws then
    if (!s.full && !target && !rt_gta) controls::disable(kBlocked, std::size(kBlocked));
    if (!target && !s.y_gta && (s.where != Where::left || within)) controls::disable(&kEnter, 1);
    if (!s.full && !target && !rt_gta && (in.pad.left_trigger || in.pad.right_trigger)) controls::disable(kMelee, std::size(kMelee));

    carry::Keys k;
    k.y = y, k.lt = in.pad.left_trigger, k.rt = in.pad.right_trigger, k.lt_ours = !lt_gta, k.triggers = !s.full;
    k.x = in.pad.buttons & kXX, k.x_throws = x_throws && lt_gta, k.free_target = nobody && !s.item && !s.armed && s.want == Do::nothing && !in.menus;
    k.board_near = within;
    k.busy = target || in.menus || (in.pad.buttons & kXLShoulder) || s.want != Do::nothing || s.pull_at || s.kick_at || s.lock.ok;
    if (!k.busy && ((y && !s.keys.y_was) || k.lt > 100 || k.rt > 100)) k.busy = react::is_ragdoll(ped) || react::getting_up(ped) || audio_out::game_paused();
    const bool pressed = y && !s.keys.y_was && !k.busy && s.where == Where::hand;
    Do what = s.keys.tick(k, s.where, now);
    float feet = 0, ground = 0;
    if (pressed && in_air(ped, feet, ground)) what = Do::ride, s.keys.y_since = 0;  // no car or door up there: at once
    if (float h = NAN; what == Do::ride && (ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING") || bail::in_water(ped, me.x, me.y, me.z - g->cfg.ped_z_offset, h)))
        what = Do::nothing, LOGI("walk: not onto the board in the water");
    const bool still = !(react::speed(ped) > 0.7f);
    switch (what) {
    case Do::nothing: break;
    case Do::other:
        triangle_is_gtas(ped, now);
        if (s.car.valid()) put_away("she gets into a car", true);
        return;
    case Do::fetch:
        return pull(now);
    case Do::pick:
        if (!seen) return to_hand("fetched", true);
        return pick(bp, now);
    case Do::ride:
        if (s.where != Where::hand) to_hand("back on it", false);
        else sheathe("the ride");
        s.want = what, s.asked = now, s.resampled = false;
        break;
    case Do::drop:
    case Do::toss: {
        const Clip& c = what == Do::drop ? kPutDown[s.side] : kThrow;
        s.skate_move = pose::can_play_skate();
        const bool swing = !s.skate_move && what == Do::toss && s.side == hold::left;
        const bool plays = !s.skate_move && !swing && (c.walks || still) && clip_play(c, now);
        if (swing) s.swing_at = now;
        s.let_go_at = now + (swing ? hold::kThrowLetGo : plays ? c.let_go_ms : 0);
        s.want = what, s.asked = now, s.resampled = false;
        break;
    }
    }
    if (s.want == Do::nothing || s.ghost) return;
    if (now - s.asked > (g->run.live() && loading() ? 45000u : 6000u)) {
        LOGW("walk: Skate is not ready (%s): the board stays in her hand", rt_status_text().c_str());
        s.want = Do::nothing;
        return;
    }
    if (!g->run.live()) return;
    static const bool steps = ini_num(g->ini_path, "step_on", 1) != 0;
    const bool air = s.want == Do::ride && in_air(ped, feet, ground);
    if (air ? !ride_from_air(feet, ground, now) : !ground_ready(now)) return;
    if (s.want == Do::ride && !air && steps && !s.no_ready_up) return ghost_start(Do::ride, now);
    if (s.want == Do::ride) {
        s.want = Do::nothing;
        s.no_ready_up = false, s.missed = 0;
        s.sim_off = 0, s.go_on = 0;
        clip_stop();
        if (!air) start_skating("Triangle");
        if (g->skate == SkateState::off) return;
        s.where = Where::ride;
        s.y_held = y;
        s.off.reset();
        const float mps = react::speed(ped);
        const bool step = !air && steps;
        if (g->life_session && !air) s.mount.begin(now, step ? carry::Gait::step : carry::Gait::plain);
        LOGI("walk: %s the board %llu ms after the press (%.1f m/s)", step ? "stepping on" : "jumping on", now - s.asked, mps);
    } else {
        ghost_start(s.want, now);
        if (!s.ghost) s.want = Do::nothing;
    }
}

// Her skateboard as a weapon is a script's (skateboard_melee). When she drops that, it asks for the board to lie there, by event:
//   in:  skate.board_drop {x, y, z, heading}: the ground under it and where its nose points, degrees; skate.board_stow {}: she drew it
//        skate.weapon {held}: she holds it as a weapon or not; skate.board_take {}: it is in her inventory but not in her hands: carry it
//        skate.board_pick {}: it lies at her feet and she picks it up as a weapon (answer: skate.board away with weapon: true)
//   out: skate.board_dropped {ok, why}; skate.board_taken {ok, why}; skate.board {state: loose | hand | riding | kept | away, x, y, z},
//        on each change and as it rolls. stays: a copy put away stays in her inventory. over: it is on its way into her right hand. away with weapon: true = the player picked it as a weapon in the wheel. kept: still hers, back under her arm after the car, the mission, the hospital
struct Asked {
    std::mutex m;
    bool drop = false, stow = false, good = false, take = false, pick = false;
    int held = -1;
    double at[4] = {};
};
Asked& asked() {
    static Asked a;
    return a;
}
void VISE_CALL on_board_drop(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string_view text(payload.data ? payload.data : "", payload.data ? payload.len : 0);
    Asked& a = asked();
    const std::lock_guard lock(a.m);
    a.drop = true;
    a.good = carry::spot_of(text, a.at);
}
void VISE_CALL on_board_stow(void*, vise_str_view_t, vise_str_view_t) {
    Asked& a = asked();
    const std::lock_guard lock(a.m);
    a.stow = true;
}

void VISE_CALL on_weapon(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string_view text(payload.data ? payload.data : "", payload.data ? payload.len : 0);
    Asked& a = asked();
    const std::lock_guard lock(a.m);
    a.held = carry::says_held(text) ? 1 : 0;
}
void VISE_CALL on_board_take(void*, vise_str_view_t, vise_str_view_t) {
    Asked& a = asked();
    const std::lock_guard lock(a.m);
    a.take = true;
}
void VISE_CALL on_board_pick(void*, vise_str_view_t, vise_str_view_t) {
    Asked& a = asked();
    const std::lock_guard lock(a.m);
    a.pick = true;
}

// Under her arm, beside whatever weapon she holds; in a car once she is out again. Returns why not.
const char* take(bool busy) {
    St& s = S();
    if (!enabled()) return "gta_walk is off or the runtime has no lifecycle";
    if (g->skate != SkateState::off || s.where == Where::ride || g->run.start_pending_until || g->hold.held || g->guard.wait) return "she is skating";
    if (bail::active()) return "she is falling";
    if (busy || forge::active() || skate_ui::park_busy()) return "the park editor, a replay or a teleport";
    const vise::NativeHandle ped = player_ped();
    if (!ped.valid() || !exists(ped)) return "no player";
    s.wields = false;
    if (s.where == Where::hand) return nullptr;
    if (!blocked(ped)) return to_hand("in her inventory", fetch::Way::none, true), nullptr;
    if (s.where != Where::off) put_away("in her inventory", true);
    s.ped = ped, s.kept = true, s.kept_mission = false, s.free_since = 0;
    return nullptr;
}

// Skate's own board lies there now, wherever it was; Skate takes it over as soon as it can. Returns why not.
const char* lay(const vise::Vec3& at, float heading, bool busy, ULONGLONG now) {
    St& s = S();
    if (!enabled()) return "gta_walk is off or the runtime has no lifecycle";
    if (g->skate != SkateState::off || s.where == Where::ride || g->run.start_pending_until || g->hold.held || g->guard.wait) return "she is skating";
    if (bail::active()) return "she is falling";
    if (busy || forge::active() || skate_ui::park_busy()) return "the park editor, a replay or a teleport";
    const vise::NativeHandle ped = player_ped();
    if (!ped.valid() || !exists(ped)) return "no player";
    const vise::Vec3 me = coords(ped);
    if (!(std::hypot(at.x - me.x, at.y - me.y, at.z - me.z) < 60.0f)) return "too far from her";
    ghost_stop("it is put down");
    clip_stop();
    const vise::NativeHandle car = s.car;
    const bool wields = s.wields, script = s.script;
    s = {};
    s.car = car, s.wields = wields, s.script = script;
    s.ped = ped;
    s.side = board_side();
    s.laid = true, s.spot = at, s.spot_heading = heading;
    s.where = Where::left;
    s.want = Do::drop, s.asked = now;
    board::lay(at, heading);
    LOGI("walk: the board lies at (%.2f, %.2f, %.2f), nose to %.0f deg: she dropped it as a weapon", at.x, at.y, at.z, heading * kRadToDeg);
    return nullptr;
}

void events_tick(bool busy, ULONGLONG now) {
    St& s = S();
    if (!g->host) return;
    Asked& a = asked();
    bool drop = false, stow = false, good = false, takes = false, picks = false;
    int held = -1;
    double at[4];
    {
        const std::lock_guard lock(a.m);
        drop = std::exchange(a.drop, false), stow = std::exchange(a.stow, false), good = a.good;
        takes = std::exchange(a.take, false), picks = std::exchange(a.pick, false), held = std::exchange(a.held, -1);
        std::memcpy(at, a.at, sizeof(at));
    }
    if (held >= 0) s.script = true;
    if (held >= 0 && s.wields != (held == 1)) {
        s.wields = held == 1;
        if (s.where == Where::off) s.keys.reset();
        LOGI("walk: she %s the board as a weapon%s", s.wields ? "holds" : "no longer holds", s.wields ? ": Triangle gets her onto it" : "");
    }
    if (stow && s.where == Where::hand && g->skate == SkateState::off && !s.over_at) {  // picked in the wheel: it goes over as with RT
        if (s.want == Do::nothing && over_begin(now, true)) s.over_held = now;
        else put_away("she draws it as a weapon");
    }
    if (picks)
        if (const char* why = grab(busy || forge::active() || skate_ui::park_busy() || audio_out::game_paused(), now)) LOGW("walk: she can't pick the board up now: %s", why);
    const bool picked = g_weapon_pick.exchange(false) && s.script && in_hand() && !s.over_at;
    static ULONGLONG picked_at = 0;
    if (picked) picked_at = now;
    bool to_weapon = picked && !over_begin(now);
    if (to_weapon) put_away("she takes it as a weapon");
    if (s.over_at && !s.over_asked && now - s.over_at >= kAskWeaponMs && s.where == Where::hand) to_weapon = s.over_asked = true, picked_at = now;
    if (drop) {
        const char* why = good ? lay({static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])},
                                     static_cast<float>(at[3]) / kRadToDeg, busy, now) : "x, y, z and heading are needed";
        if (why) LOGW("walk: the dropped weapon can't become the board: %s", why);
        const std::string text = std::string("{\"ok\":") + (why ? "false" : "true") + ",\"why\":\"" + (why ? why : "") + "\"}";
        vise::Host(g->host).emit_event("skate.board_dropped", text, VISE_EVENT_EMIT_DEFERRED);
    }
    static const char* told = nullptr;
    if (takes) {
        // L1 is still down from that pick: a take in the same moment is not her choosing another weapon
        const char* why = picked_at && now - picked_at < 1500 ? "it was just picked as the weapon" : take(busy);
        if (why) LOGW("walk: the board in her inventory can't be carried now: %s", why);
        const std::string text = std::string("{\"ok\":") + (why ? "false" : "true") + ",\"why\":\"" + (why ? why : "") + "\"}";
        vise::Host(g->host).emit_event("skate.board_taken", text, VISE_EVENT_EMIT_DEFERRED);
        told = nullptr;
    }
    static vise::Vec3 told_at{};
    static ULONGLONG next = 0;
    const bool out = s.where == Where::loose || s.where == Where::left;
    const char* is = g->skate != SkateState::off || s.where == Where::ride ? "riding" : s.where == Where::hand ? s.over_at && s.over_asked ? "away" : "hand" : out ? "loose" : s.kept ? "kept" : "away";
    vise::Vec3 p = s.spot;
    const bool seen = out && board::where(p);
    const bool rolled = seen && now >= next && std::hypot(p.x - told_at.x, p.y - told_at.y, p.z - told_at.z) > 1.0f;
    if (is == told && !drop && !rolled && !to_weapon) return;
    told = is, told_at = p, next = now + 500;
    char text[160];
    if (seen || (out && s.laid)) std::snprintf(text, sizeof(text), "{\"state\":\"%s\",\"x\":%.3f,\"y\":%.3f,\"z\":%.3f}", is, p.x, p.y, p.z);
    else std::snprintf(text, sizeof(text), "{\"state\":\"%s\"%s%s%s}", is, to_weapon ? ",\"weapon\":true" : "", s.over_at ? ",\"over\":true" : "", gates::board_stays() ? ",\"stays\":true" : "");
    vise::Host(g->host).emit_event("skate.board", text, VISE_EVENT_EMIT_DEFERRED);
}
}  // namespace walk


// ---------------------------------------------------------------------------------------------------------------
// tick
// ---------------------------------------------------------------------------------------------------------------

// Off the board (a fall Leonida has, walking with it, a while after a ride): out of the map she goes back to the last place
// she stood. Out of the map = falling with no ground at all below her, and ground above her or far under the sea already
// (inside a building there is none above either; off a tall roof the ground may only not be loaded yet). (Riding: fall_guard_tick.)
void void_net_tick() {
    static bool have = false;
    static vise::Vec3 safe{};
    static ULONGLONG next = 0, since = 0, until = 0, quiet = 0;
    const ULONGLONG now = GetTickCount64();
    if (g->skate != SkateState::off || bail::active() || walk::carrying()) until = now + 8000;
    if (!g->cfg.fall_guard || now >= until) return void(have = false);
    if (g->skate != SkateState::off) {
        since = 0;
        if (g->guard.have_safe) have = true, safe = g->guard.safe;
        return;
    }
    if (now < next) return;
    next = now + 100;
    const vise::NativeHandle ped = player_ped();
    const vise::Vec3 at = coords(ped);
    if (!std::isfinite(at.x + at.y + at.z)) return;
    float z = NAN;
    if (ground_probe(at.x, at.y, at.z + 0.5f, z, nullptr)) {
        since = 0;
        if (at.z - z < 1.4f && !ent_bool(nh::IS_ENTITY_DEAD, ped, "IS_ENTITY_DEAD")) have = true, safe = {at.x, at.y, z};
        return;
    }
    const bool lost = have && now >= quiet && at.z < safe.z - 1.0f && std::hypot(at.x - safe.x, at.y - safe.y) < 80.0f &&
                      react::velocity(ped).z < -2.0f && !ent_bool(0xED6A4B3D621CD89Cull, ped, "IS_PED_SWIMMING") &&
                      (at.z < -25.0f || ground_probe(at.x, at.y, safe.z + 3.0f, z, nullptr) || ground_probe(at.x, at.y, safe.z + 80.0f, z, nullptr));
    if (float h = NAN; lost && bail::in_water(ped, at.x, at.y, at.z, h)) return void(since = 0);  // sinking, not yet swimming
    if (!lost) return void(since = 0);
    if (!since) since = now;
    if (now - since < 180) return;
    since = 0, quiet = now + 3000;
    LOGW("safety net: out of the map at (%.2f, %.2f, %.2f), ground above at %.2f: back to (%.2f, %.2f, %.2f)", at.x, at.y, at.z, z, safe.x,
         safe.y, safe.z);
    place_ped(ped, {safe.x, safe.y, safe.z + g->cfg.ped_z_offset});
    react::set_velocity(ped, {0, 0, 0});
    bail::landed_again();
}

// The marker on foot with the board in her hand, from Leonida's wheel: LB + D-pad down / up while it is up, or its MODS tab. It
// is the ride's marker too: the newest one counts, wherever it was placed (forge::spot is also the way back on the board).
namespace foot_marker {
constexpr float kFar = 100.0f;  // m: from here on the place is loaded first, as for a saved teleport
forge::Spot mine{}, to{};
uint32_t rides = 0;             // markers placed on the board when mine was

// A marker placed on the board since then takes over.
void newest() {
    if (!mine.valid || marker::place_count() == rides) return;
    if (forge::spot.valid && forge::spot.x == mine.x && forge::spot.y == mine.y) forge::spot = {};
    mine = {};
}

void put(const vise::NativeHandle& ped, const forge::Spot& s) {
    place_ped(ped, {s.x, s.y, s.z + g->cfg.ped_z_offset});
    set_heading(ped, s.yaw);
    react::set_velocity(ped, {0, 0, 0});
}

void act(int pick) {
    const vise::NativeHandle ped = player_ped();
    const vise::Vec3 at = coords(ped);
    if (!std::isfinite(at.x + at.y + at.z)) return;
    if (pick == 1) {
        float z = NAN;
        if (walk::jumping() || !ground_probe(at.x, at.y, at.z + 0.5f, z, nullptr) || at.z - z > 1.5f)
            return LOGI("marker: not placed: she is not on the ground");
        mine = {true, at.x, at.y, at.z - g->cfg.ped_z_offset, heading_rad(ped)};
        rides = marker::place_count();
        forge::spot = mine;
        return LOGI("marker: placed on foot at (%.2f, %.2f, %.2f), ground %.2f", at.x, at.y, at.z, z);
    }
    to = forge::spot;
    if (SvVec3 m{}; !to.valid && marker::where(m)) to = {true, m.x, m.y, m.z, heading_rad(ped)};
    if (!to.valid) return LOGI("marker: none placed yet");
    const float far_off = std::hypot(at.x - to.x, at.y - to.y);
    LOGI("marker: back on foot to (%.2f, %.2f, %.2f), %.1f m away", to.x, to.y, to.z, far_off);
    if (far_off < kFar) return put(ped, to);
    const float xyz[3] = {to.x, to.y, to.z};
    g_foot_marker_trip = true;
    skate_ui::park_begin(ped, g->cfg.ped_z_offset, xyz, to.yaw * kRadToDeg);
}

// `can`: the pad is the game's. `pick`: from the MODS tab.
void tick(uint16_t buttons, bool can, int pick, ULONGLONG now) {
    static uint16_t was = 0;
    static ULONGLONG lb_at = 0;
    static int slow = 0;
    static bool wheel = false;
    const uint16_t hit = buttons & ~was;
    was = buttons;
    newest();
    if (!skate_ui::park_busy()) g_foot_marker_trip = false;
    if (!can || !walk::in_hand() || skate_ui::park_busy()) return void(lb_at = 0);
    if (!(buttons & kXLShoulder)) lb_at = 0, slow = 0, wheel = false;
    else {
        if (hit & kXLShoulder) lb_at = now;
        slow = hold_menu::slowed(g->last_frame_dt, g->last_wall_dt) ? slow + 1 : 0;
        // the wheel slows the game; held this long it is up in any case
        wheel = wheel || (lb_at && (slow >= 2 || now - lb_at >= 400));
        if (wheel && (hit & (kXDpadDown | kXDpadUp))) pick = hit & kXDpadDown ? 1 : 2;
        if (wheel) controls::suppress_phone();
    }
    if (!pick) return;
    LOGI("marker: '%s' picked with the wheel, on foot", pick == 1 ? "Place marker" : "Return to marker");
    act(pick);
}
}  // namespace foot_marker

void tick_body() {
    Plugin& p = *g;
    ++p.ticks;
    testbridge::tick(&test_command);  // 2026-12-10: before the pad read, so a `pad` command counts this tick
    skel::timing_note_tick();
    const int64_t tm0 = perf::now();
    try_attach_menu();
    native_ride::sync(p);
    const float dt = step_dt();
    perf::tick_begin(p.last_frame_dt, p.last_wall_dt);
    perf::add(perf::kMenu, tm0);
    // 2026-12-09 forge: while the park editor runs (or its buttons are still down after it closed) it gets the raw
    // pad; every other reader (chords, menus, Skate, probes) sees a neutral pad
    const SvPad raw_pad = p.pad.read();
    SvPad pad = raw_pad;
    const auto* menu_api=p.menu;
    const bool vise_open=menu_api && menu_api->size>=sizeof(MenuExtV1) && menu_api->is_menu_open &&
                         GetModuleHandleW(L"vise-menu.asi") && menu_api->is_menu_open()!=0;
    rideclip::menu_open=vise_open;  // 2026-12-14 (user): no editor / replay / start key reaches us while VISE Menu is open
    const bool game_pause=p.skate==SkateState::active && audio_out::game_paused();
    const bool focused_pad=rideclip::focused();
    const bool mouseActive=focused_pad && !vise_open && !game_pause && !rideclip::handed_off &&
        (forge::active() || rideclip::playing);
    const bool startingMouse=mouseActive && !editor_mouse::listening;
    editor_mouse::begin_frame(mouseActive);
    static bool motionSeen=false;
    if(startingMouse){
        motionSeen=false;
        LOGI("Editor mouse: %s",editor_mouse::remove_watch?"SDL3 event watch registered":"cursor fallback only");
    }
    if(!motionSeen && editor_mouse::frame.relative){
        LOGI("Editor mouse: SDL3 relative movement received");
        motionSeen=true;
    }
    const bool ordinary=p.skate==SkateState::active && !rideclip::playing && !forge::wants_pad();
    const bool menu_input=focused_pad && !vise_open && ((raw_pad.buttons&kXStart) || rideclip::held(VK_ESCAPE));
    const bool entering=ordinary && (menu_input || (game_pause && audio_out::user_menu()));
    const bool manual=photo_guard::live.active && focused_pad && rideclip::pressed(keys::replay);
    const auto photo=photo_guard::live.tick(ordinary,entering,game_pause,
        photo_guard::live.active && !game_pause && camera::gameplay_rendering(),manual,GetTickCount64());
    if(photo==photo_guard::Event::release){
        camera::off("GTA menu while riding",true);
        pad_menu::close_for_replay();
        rideclip::capturing=false;
        LOGI("Photo mode: live skating suspended, GTA owns camera and effects");
    }
    if(photo==photo_guard::Event::resume){
        rideclip::waiting=true;
        LOGI("Photo mode: returning to live skating");
    }
    if(photo_guard::live.active){
        pad={};pad.connected=raw_pad.connected;
        rideclip::request=false;
    }
    const bool can_replay = !photo_guard::live.active && !vise_open && p.skate==SkateState::active && p.run.live() && !forge::wants_pad()
        && !skate_ui::menu_open() && !game_pause && rideclip::focused();
    if(p.skate==SkateState::off) rideclip::waiting=false;
    auto& flight=rideclip::flight;
    const bool allowFlight=can_replay && !rideclip::playing && !rideclip::waiting &&
        !pad_menu::menu_wanted() && !bail::active() && !entering && !gun::aiming;
    static bool noclip_ask=false;  // picked in the phone app
    const bool noclip=std::exchange(noclip_ask,false) && allowFlight;
    if(flight.chord(raw_pad.connected?raw_pad.buttons:0,allowFlight && !(raw_pad.buttons&kXLShoulder)) || noclip){
        if(!flight.on){
            flight.on=true;
            flight.origin=p.out.skater_position;
            flight.facing=heading_rad(player_ped());
            flight.az=p.out.camera_valid?p.out.camera_rotation.z*kDegToRad:flight.facing;
            flight.tilt=-.20f;
            rideclip::visual=rideclip::capturing=false;
            LOGI("Skate noclip ON");
        } else flight.leaving=true;
    }
    if(flight.on){
        flight.input=allowFlight ? raw_pad : SvPad{};
        pad={}; pad.connected=raw_pad.connected;
        rideclip::request=false;
    }
    if(rideclip::take_pad(pad,can_replay && !flight.on) && !forge::wants_pad())
        pad_menu::close_for_replay();
    uint32_t r = p.reqs.exchange(0);
    const bool ridingNow=p.skate!=SkateState::off && focused_pad;
    bool on_board_now=false;  // a start that is not the user taking the board in hand
    bool stepping_off=false;
    bool stop_now=false;  // a stop that must not wait for her to step off the board
    const bool emergency=rideclip::escape_chord(raw_pad.buttons,GetTickCount64(),ridingNow);
    if(emergency){
        LOGI("Skate: emergency stop requested");
        r|=kRStop;
        stop_now=true;
    }
    if(rideclip::playing){
        // A transient system pause (0x21 in the ride log) is not a user menu.
        const bool menu=menu_input || (game_pause && audio_out::user_menu()) ||
                        (rideclip::handed_off && game_pause);
        const bool resume=rideclip::handed_off && can_replay &&
            ((rideclip::edge & rideclip::share) || rideclip::pressed(keys::replay));
        const bool gameplay=rideclip::handed_off && can_replay && !menu && camera::gameplay_rendering();
        const auto transition=rideclip::transfer(menu,resume,gameplay,GetTickCount64());
        if(transition==rideclip::Transfer::release){
            camera::off("GTA pause / photo mode",true);
            LOGI("Replay: camera and controls released. Create or %s resumes after closing GTA menus.",
                 keys::name(keys::replay).c_str());
        }
        if(transition==rideclip::Transfer::resume)
            LOGI("Replay: resumed paused after GTA menu");

    }
    const ULONGLONG now = GetTickCount64();
    ui_gate::tick(raw_pad, p.skate != SkateState::off || p.hold.held || p.guard.wait || bail::active() || flight.on || rideclip::playing || rideclip::handed_off ||
                  photo_guard::live.active || forge::active() || forge::wants_pad() || skate_ui::park_busy(), now);
    gates::watch_screens(p.skate == SkateState::off && walk::carrying());
    {
        if(rideclip::pressed(keys::editor) && focused_pad && !vise_open && !game_pause && !rideclip::playing &&
           !photo_guard::live.active && !forge::active() && !skate_ui::park_busy() &&
           !audio_out::game_paused() && !ui_gate::open()) forge::request_enter(keys::name(keys::editor).c_str());
        if(rideclip::pressed(keys::start_stop) && focused_pad && !vise_open && !game_pause && !rideclip::playing &&
           !photo_guard::live.active && !forge::wants_pad() && !skate_ui::park_busy() &&
           !rideclip::held(VK_MENU) && !audio_out::game_paused() && !ui_gate::open())
            r|=p.skate==SkateState::off?kRStart:kRStop;
        if (r & kRForge) forge::request_enter("VISE Menu");
        forge::TickIn fi;
        fi.ped = player_ped();
        fi.pad = pad;
        fi.sony=rideprefs::icons==1 || (!rideprefs::icons && p.pad.sony);
        fi.skating = p.skate != SkateState::off;
        fi.player_free = forge::enter_pending() && !p.hold.held && !skate_ui::park_busy() && blocked(fi.ped) == nullptr;
        fi.dt = dt;
        fi.vise_open = vise_open;
        forge::tick(fi);
        if (forge::wants_skate_stop()) r |= kRStop, stop_now = true;
        if (forge::wants_skate_start()) r |= kRStart, on_board_now = true;  // 2026-12-09 (user): editor exit -> back on the board
        if (forge::wants_pad()) {
            pad.buttons = 0;
            pad.left_trigger = pad.right_trigger = 0;
            pad.left_x = pad.left_y = pad.right_x = pad.right_y = 0;
        }
    }
    bool lb_left_edge = false;
    const char* menu_chord = nullptr;  // 2026-12-11 menu-cleanup: what asked for the skate menu this tick
    uint16_t lr_mask = 0;
    {  // 0.7.0 chords, read from the raw pad and only listened to (nothing is disabled on foot: LB keeps GTA's wheel):
       // LB + d-pad right = skate menu (LB + d-pad left was start / stop until chain52: the board is a weapon now). Edge-triggered; a left / right press made
       // while LB is held is masked from Skate (no gesture) and can't fire again until that direction is released.
        static uint16_t prev = 0, latched = 0;
        const uint16_t b = pad.buttons, rise = static_cast<uint16_t>(b & ~prev);
        prev = b;
        latched &= b;
        const bool sl = pad_menu::start_left();  // ini pad_menu_start_dpad=right: the menu is on the left
        const uint16_t next_bit = sl ? kXDpadRight : kXDpadLeft;
        const char* next_n = sl ? "right" : "left";
        if ((b & kXLShoulder) && pad_menu::lr_taken()) {  // 2026-12-14 (user): left / right step a Settings value
            latched |= static_cast<uint16_t>(b & (kXDpadLeft | kXDpadRight));
        } else if (b & kXLShoulder) {
            if ((rise & next_bit) && !(latched & next_bit)) menu_chord = next_n;
            latched |= static_cast<uint16_t>(b & (kXDpadLeft | kXDpadRight));
        }
        lr_mask = latched;
        // 2026-12-11 lb-menu: LB + d-pad right (the other side from start / stop; set above) or VISE Menu "Open skate
        // menu" = the skate menu: the card as a static menu (pad_menu.cpp) when the overlay can draw, else the game's
        // list menu (skate_ui.cpp). LB + Back no longer does anything.
        if (r & kRMenu) menu_chord = "(VISE Menu row)";
        if (menu_chord && !pad_menu::on_phone() && !ui_gate::open()) {
            const bool card = pad_menu::takes_menu() && !skate_ui::menu_open();
            LOGI("chord: LB + %s -> skate menu (%s)", menu_chord, card ? "card" : "game list menu");
            if (card) pad_menu::request_toggle();
            else skate_ui::menu_request_toggle(), lb_left_edge = true;
        }
    }
    {  // 0.5.0 skate list menu (LB + d-pad right; 2026-12-11: LB + Back removed): opening needs a free (or skating) player on foot
        bool can_open = false;
        if (lb_left_edge || skate_ui::menu_open())
            can_open = !skate_ui::park_busy() && blocked(player_ped()) == nullptr;
        switch (skate_ui::menu_tick(pad, can_open, p.skate != SkateState::off)) {
            case skate_ui::Pick::toggle_skate: r |= p.skate != SkateState::off ? kRStop : kRStart; break;
            case skate_ui::Pick::park: r |= kRPark; break;
            default: break;
        }
    }
    // 2026-12-09 padmenu: the gamepad card (pad_menu.cpp). LB held: d-pad left = next page (chord block above), d-pad
    // right = start / stop (chord block), list pages take d-pad up / down + A / B (hidden from Skate and the quick menu
    // until released; on foot the game's controls are disabled while a list page is up).
    bool lb_on_foot_ok = false, lb_paused = false, wheel_open = false;
    pad_menu::TickOut pm;
    {
        pad_menu::TickIn pin;
        pin.buttons = pad.buttons;
        {  // review M2: VISE Menu reads the same d-pad / A / B: the card ignores the pad while it is open and until
           // every button is released after it closed (the B that closed VISE Menu must not close the card)
            static bool vm_block = false;
            vm_block = vise_open || (vm_block && pad.buttons != 0);
            if (vm_block) pin.buttons = 0;
        }
        pin.riding = p.skate == SkateState::active && p.run.live();
        pin.list_menu_open = skate_ui::menu_open() || skate_ui::pad_blocked(pad);
        pin.view_on = g_view_on.load();
        pin.board_out = p.skate != SkateState::off || bail::active();  // 2026-12-09 cardstyle2
        if (pad_menu::configured() && ((pad.buttons & kXLShoulder) || pad_menu::menu_wanted() || pad_menu::leaving_phone())) {
            lb_paused = audio_out::game_paused();
            lb_on_foot_ok = p.skate == SkateState::off && !p.hold.held && !skate_ui::park_busy() && !ui_gate::open() &&
                            blocked(player_ped()) == nullptr;
        }
        pin.paused = lb_paused;
        pin.on_foot_ok = lb_on_foot_ok;
        pin.carrying = walk::carrying();
        pin.phone_out = pad_menu::leaving_phone() &&
                        ent_bool(0x7D0DA88AD501AD08ull, player_ped(), "IS_PED_RUNNING_MOBILE_PHONE_TASK");
        pm = pad_menu::tick(pin);
        if (pm.phone_back) controls::cancel_phone();
        if (pm.host == pad_menu::Host::skate_toggle) r |= p.skate != SkateState::off ? kRStop : kRStart;
        if (pm.host == pad_menu::Host::noclip) noclip_ask = true;
        if (pm.host == pad_menu::Host::park) r |= kRPark;
        if (pm.host == pad_menu::Host::tp_go && pm.tp >= 0) tp_pick = pm.tp, r |= kRPark;  // 2026-12-10 (user)
        if (pm.host == pad_menu::Host::tp_add) {  // 2026-12-10 (user): save where the player stands
            const vise::NativeHandle pp = player_ped();
            const vise::Vec3 at = coords(pp);
            const int i = std::isfinite(at.x + at.y + at.z) ? teleports::add(at.x, at.y, at.z, heading_rad(pp) * kRadToDeg) : -1;
            LOGI("teleport: saved '%s' at (%.2f, %.2f, %.2f) heading %.1f deg (teleports_user.txt)", teleports::name(i),
                 at.x, at.y, at.z, heading_rad(pp) * kRadToDeg);
        }
        if (pm.host == pad_menu::Host::view_toggle) on_view_toggle(nullptr, g_view_on.load() ? 0 : 1);
        {  // 2026-12-11 menu-cleanup: "Free camera (World Labels)". VISE has no plugin -> Luau call, so we press the
           // script's own key (F8, tools/luau/world_labels.luau) for 100 ms.
           // shortcut: a synthetic key press, breaks if the script's key changes; replace when VISE gets a plugin event bus.
            static ULONGLONG f8_up_at = 0;
            auto f8 = [](bool up) {
                INPUT in{};
                in.type = INPUT_KEYBOARD;
                in.ki.wVk = VK_F8;
                in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
                return SendInput(1, &in, sizeof(in));
            };
            DWORD fg_pid = 0;
            if (pm.host == pad_menu::Host::free_cam && !f8_up_at &&
                (GetWindowThreadProcessId(GetForegroundWindow(), &fg_pid), fg_pid != GetCurrentProcessId())) {
                // review M1: SendInput goes to whatever window has focus; only press F8 while the game has it
                LOGW("free camera: skipped, the game window is not in the foreground (F8 not sent)");
            } else if (pm.host == pad_menu::Host::free_cam && !f8_up_at) {
                const UINT sent = f8(false);
                f8_up_at = now + 100;
                LOGI("free camera: F8 pressed for the World Labels script (SendInput -> %u; the script logs "
                     "'world_labels:' when it toggles)", sent);
            } else if (f8_up_at && now >= f8_up_at) {
                f8(true);
                f8_up_at = 0;
            }
        }
        if (pm.suppress_game && p.skate == SkateState::off) controls::suppress();  // riding: skate_tick suppresses
        // 2026-12-09 cardstyle2: while the board is out (skating, activating, a bail handoff on foot) the game's weapon
        // / item / character wheels stay shut on LB (skate_tick's full set covers skating when suppress_controls=1;
        // this small set also covers the handoff and suppress_controls=0)
        // Riding, LB opens Leonida's wheel beside Skate's own LB list (hud_overlay.cpp). Skate's own menu closes it.
        wheel_open = controls::set_wheel_passthrough(p.skate == SkateState::active && !game_pause && !vise_open &&
                                                     !rideclip::playing && !forge::wants_pad() && !skate_ui::menu_open() &&
                                                     (!pm.active || pm.marker_page)) &&
                     (raw_pad.buttons & kXLShoulder);
        {  // the first few LB presses on the board: what the game reads, to check that its wheel can open
            static bool was = false;
            static int logged = 0;
            if (wheel_open && !was && logged < 3) ++logged, controls::log_pressed("LB while skating (wheel let through)");
            if (wheel_open && !was) gates::note("LB pressed on the board");
            was = wheel_open;
        }
        if (pin.board_out && !rideclip::handed_off && !photo_guard::live.active) controls::suppress_wheel();
    }
    // Read physical input before Skate's synthetic marker hold. Pre-arm
    // on the shoulder, including the first frame of a simultaneous tap.
    static rideclip::PhoneGuard phone;
    const bool gameOwns=game_pause || vise_open || photo_guard::live.active ||
                         rideclip::handed_off || !focused_pad || !raw_pad.connected;
    // Cover the first Create press, F6 entry, paused editor, and the
    // neutral-input wait on exit. Circle must remain available to GTA.
    const bool replayInput=rideclip::playing || rideclip::waiting ||
        (can_replay && ((raw_pad.buttons & kXBack) || rideclip::held(keys::replay) || rideclip::request.load()));
    // Riding without LB the D-pad is Leonida's, phone included: only LB + up is the marker's.
    const bool dpadFree=p.skate==SkateState::active && !gameOwns && !replayInput && !pm.active && !flight.on &&
        !bail::active() && !p.guard.wait && !forge::wants_pad() && !skate_ui::menu_open() && !(raw_pad.buttons & kXLShoulder);
    const bool skateOwnsUp=(p.skate!=SkateState::off && !(dpadFree && controls::dpad_game())) || p.guard.wait || bail::active() ||
        forge::wants_pad() || (r&kRStart);
    const bool owned=skateOwnsUp || pm.active;
    const bool arm=skateOwnsUp || replayInput || pm.active;
    const bool cancel=(raw_pad.buttons&kXB) && !replayInput;
    const bool guardUp=phone.tick(owned,raw_pad.buttons&kXDpadUp,gameOwns,cancel,arm);
    if(guardUp)controls::suppress_phone();
    // Riding, d-pad down also shows Leonida's HUD and minimap. LB + down is the marker; menus and the editor use down too.
    controls::set_hud_passthrough(p.skate==SkateState::active && !gameOwns && !replayInput && !pm.active &&
        !forge::wants_pad() && !skate_ui::menu_open() && !(raw_pad.buttons & kXLShoulder));
    controls::set_dpad_passthrough(dpadFree, raw_pad.buttons & kXY);
    {  // Her phone while she rides: its buttons, the camera stick and her arms are Leonida's, and she rolls on. Skate gets the
       // pad back once every button is up again.
        static ULONGLONG up_at = 0;
        static bool out = false, wait_up = false;
        {  // a tap of D-pad up: what stands against the phone, and whether it came
            static bool was_up = false;
            static ULONGLONG look_at = 0;
            const bool up = dpadFree && (raw_pad.buttons & kXDpadUp);
            if (up && !was_up) {
                static int logged = 0;
                if (logged < 6) ++logged, controls::log_pressed("D-pad up on the board");
                gates::note("D-pad up on the board");
                look_at = now + 1200;
            }
            was_up = up;
            if (look_at && now >= look_at) look_at = 0, gates::note("1.2 s after D-pad up");
        }
        const bool can = p.skate == SkateState::active && controls::dpad_game() && !gun::aiming;
        static ride_phone::Phone her;
        ride_phone::In pi;
        pi.can = can, pi.now = now;
        {  // pressed on its own, not what is left of LB + up once LB is let go: the game does not get that one either
            static bool was_down = false, fresh = false;
            const bool down = raw_pad.buttons & kXDpadUp;
            if (!down || !dpadFree) fresh = false;
            else if (!was_down) fresh = true;
            was_down = down;
            pi.press = fresh;
        }
        if (pi.press) up_at = now;
        const bool look = can && (pi.press || out || (up_at && now - up_at < 4000));
        int state = -1;
        if (look) {
            pi.task = ent_bool(0x7D0DA88AD501AD08ull, player_ped(), "IS_PED_RUNNING_MOBILE_PHONE_TASK");
            vise::NativeCall c;
            c.push_handle(player_ped());
            if (nat(0xA0567FFC02A30D36ull, c, "_GET_MOBILE_PHONE_STATE_FOR_PED")) state = c.return_i32(0);
            pi.state = state > 0;
            // how the phone comes up and what it does to the camera, change by change
            static int seen = -9, told = 0;
            const bool gta = camera::gameplay_rendering();
            const int is = (state + 1) * 4 + (pi.task ? 2 : 0) + (gta ? 1 : 0);
            if (is != seen && told < 60)
                ++told, LOGI("phone while skating: %llu ms after D-pad up: task %d, state %d, GTA's camera %d", now - up_at, pi.task, state, gta);
            seen = is;
        }
        const bool was = out;
        const ride_phone::Out po = her.tick(pi);
        out = po.out;
        camera::g_phone_camera.store(po.camera);
        camera::g_phone_task.store(pi.task);
        ainj::set_phone_hold(po.camera || po.out);
        pose::set_phone_arm(po.out && pi.task && p.skate == SkateState::active);
        if (out != was) {
            LOGI("phone while skating: %s", out ? "out, the pad is GTA's" : "away");
            camera::g_phone.store(out);
            controls::set_phone_passthrough(out);
            wait_up = !out;
        }
        wait_up = wait_up && p.skate == SkateState::active && (raw_pad.buttons || raw_pad.left_trigger > 30 || raw_pad.right_trigger > 30);
        if (out || wait_up) {
            const uint32_t packet = pad.packet;
            pad = SvPad{};
            pad.connected = raw_pad.connected;
            pad.packet = packet;
        }
    }
    bool gta_list = false;
    {  // Leonida's own hold menus (D-pad held, LB wheel): the pad is Leonida's until they close; she rolls on, steered by the left stick.
        static hold_menu::Menu menu;
        static ULONGLONG since = 0;
        static float least = 1;
        static int logged = 0;
        static bool told = false, lb = false;
        hold_menu::In hi;
        hi.can = controls::hold_menus() && (dpadFree || (wheel_open && !gameOwns && !replayInput && !bail::active() && !flight.on)) &&
                 !gun::aiming && !camera::g_phone.load() && (controls::dpad_game() || wheel_open);
        hi.lb_menu = wheel_open && pad_menu::on_phone();  // the old LB list has face buttons of its own
        hi.buttons = raw_pad.buttons;
        hi.lt = raw_pad.left_trigger, hi.rt = raw_pad.right_trigger, hi.rx = raw_pad.right_x, hi.ry = raw_pad.right_y;
        hi.slow = hold_menu::slowed(p.last_frame_dt, p.last_wall_dt);
        hi.now = now;
        const hold_menu::Out ho = menu.tick(hi);
        controls::set_hold_passthrough(ho.on, ho.lb, ho.list);
        {  // the wheel is up: LB + D-pad up / down is still the marker's
            static uint16_t was = 0;
            const uint16_t hit = raw_pad.buttons & ~was;
            if (ho.wheel && (hit & (kXDpadDown | kXDpadUp))) g_marker_pick = hit & kXDpadDown ? 1 : 2;
            was = raw_pad.buttons;
        }
        gta_list = ho.list;
        {  // The list's camera rows: the game leaves them out while Skate's camera is on screen, so they are ours (camera_rows.cpp).
           // Camera switches Skate's two cameras, First person Leonida's own view mode, unless something else already did.
            static uint16_t was = 0;
            static ULONGLONG fp_at = 0;
            static bool fp_was = false;
            camera_rows::View rows;
            rows.on = ho.list && camera_rows::enabled();
            if (rows.on) {
                rows.ps = rideprefs::icons == 1 || (!rideprefs::icons && p.pad.sony);
                vise::NativeCall mark;
                rows.destination = nat(0x3954A11BDFD4E440ull, mark, "IS_WAYPOINT_ACTIVE") && mark.return_bool(0);
                rows.camera = camera::g_type.load() ? 1 : 0;
                const uint16_t key = camera_rows::camera_button(rows.destination) == camera_rows::Button::circle ? kXB : kXX;
                const uint16_t cine_key = camera_rows::cinematic_button(rows.destination) == camera_rows::Button::cross ? kXA : kXB;
                const uint16_t hit = raw_pad.buttons & ~was;
                if ((hit & cine_key) && p.skate == SkateState::active) camera::set_cinematic(!camera::cinematic());
                else if (hit & (key | kXY)) camera::set_cinematic(false);
                if (hit & key) {
                    rows.camera ^= 1;
                    camera::g_type.store(rows.camera);
                    LOGI("hold menu: Camera -> Skate's %s camera", rows.camera ? "high" : "low");
                }
                if (hit & kXY) fp_at = now + 150, fp_was = camera::first_person();
            }
            camera_rows::publish(rows);
            if (fp_at && now >= fp_at) {
                fp_at = 0;
                if (p.skate == SkateState::active && camera::first_person() == fp_was) camera::toggle_first_person();
            }
            was = raw_pad.buttons;
            static int seen = 0;
            static uint16_t was_b = 0;
            const uint16_t face = raw_pad.buttons & (kXX | kXY | kXB);
            if (ho.list && (face & ~was_b) && seen < 12) ++seen, controls::log_pressed(face & kXX ? "D-pad down list, X" : face & kXY ? "D-pad down list, Y" : "D-pad down list, B");
            was_b = face;
        }
        if (ho.opened) since = now, least = 1, told = false;
        if (ho.on) {
            lb = ho.lb;
            if (p.last_wall_dt > 0) least = std::min(least, p.last_frame_dt / p.last_wall_dt);
            if (!told && now - since > 600 && logged < 12) {
                gates::note(lb ? "LB held for 0.8 s" : "D-pad held for 0.8 s");
                told = true, ++logged;
                controls::log_pressed(lb ? "hold menu, LB" : "hold menu, D-pad");
                controls::log_time_scale();
            }
        }
        if (ho.closed && logged <= 12)
            LOGI("hold menu: %s closed after %llu ms, the game's slowest was %.2f of real time%s", lb ? "LB" : "D-pad", now - since, least,
                 least < .6f ? "" : " (no slow motion: no menu came up?)");
        pad.buttons = static_cast<uint16_t>(pad.buttons & ~ho.hide);
        if (ho.hide_lt) pad.left_trigger = 0;
        if (ho.hide_rt) pad.right_trigger = 0;
        if (ho.hide_stick) pad.right_x = pad.right_y = 0;
    }
    {  // Create is Skate's replay and the touchpad Leonida's map, but the game sees both as its View button: the map stays
       // blocked during a Create press and shortly after it.
        static ULONGLONG replay_at = 0, check_at = 0, last_tick = 0;
        const bool stood_still = last_tick && now - last_tick > 400;  // no ticks run while the map is open
        last_tick = now;
        static bool was_down = false, logged = false;
        if (replayInput) replay_at = now;
        const bool riding = p.skate == SkateState::active && !vise_open && !forge::wants_pad() && !skate_ui::menu_open();
        controls::set_map_passthrough(riding && !(raw_pad.buttons & kXLShoulder) && now - replay_at > 300);
        const bool down = p.pad.touchpad();
        if (down && !was_down && riding && !game_pause) {
            if (!logged) controls::log_pressed("map button (touchpad) while skating");
            logged = true;
            check_at = now + 1500;
        }
        was_down = down;
        if (check_at && (game_pause || stood_still || now >= check_at)) {
            LOGI("map button: %s", game_pause || stood_still ? "the game opened its map / pause screen" : "no map after 1.5 s");
            check_at = 0;
        }
    }
    static bool replayGuard=false;
    if(replayGuard!=(guardUp && replayInput)){
        replayGuard=guardUp && replayInput;
        LOGI("Phone: replay input guard %s (Up %d, Create %d)",replayGuard?"on":"off",
             int(bool(raw_pad.buttons&kXDpadUp)),int(bool(raw_pad.buttons&kXBack)));
    }
    // While the menu is open (and until the buttons are up after it closed) Skate gets a neutral pad.
    SvPad run_pad = pad;
    if (skate_ui::pad_blocked(pad)) {
        run_pad = SvPad{};
        run_pad.connected = pad.connected;
        run_pad.packet = pad.packet;
    }
    run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~lr_mask);  // 0.7.0: LB + left / right are ours
    run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~pm.mask);  // 2026-12-09 padmenu: list-page presses
    {  // 2026-12-09 go-to marker on a TAP of LB + d-pad up: Skate's runtime only fires on a 0.2..1.0 s hold, and holding
       // d-pad up reached GTA's phone (scan app). On the press we feed the runtime LB + up for up to goto_hold_ms (or
       // until the marker return lands) and hide the real d-pad up from it otherwise.
        static ULONGLONG synth_until = 0;
        static bool prev_up = false;
        static rideclip::MarkerTap markerTap;
        static ULONGLONG place_until = 0;
        int pick = g_marker_pick.exchange(0);  // with Leonida's wheel up (its MODS tab, or LB + D-pad): 1 place, 2 return
        const bool markerInput=!flight.on && p.skate==SkateState::active && !gameOwns && !rideclip::playing &&
            !forge::wants_pad() && !skate_ui::menu_open() && (!pm.active || pm.marker_page);
        foot_marker::tick(raw_pad.buttons, !gameOwns && !pm.active && !forge::wants_pad() && !skate_ui::menu_open() && !flight.on, walk::in_hand() ? pick : 0, now);
        if (walk::in_hand()) pick = 0;
        if (pick) LOGI("marker: '%s' picked with the wheel%s", pick == 1 ? "Place marker" : "Return to marker", markerInput ? "" : " (not now)");
        if (pick == 1 && markerInput) place_until = now + 300;  // Skate's own LB + D-pad down, long enough for it to see
        if (hold_menu::slowed(p.last_frame_dt, p.last_wall_dt)) {  // Skate counts the hold in the game's time, and the wheel slows that
            const auto more = static_cast<ULONGLONG>(p.last_wall_dt * 1000.f);
            if (synth_until) synth_until += more;
            if (place_until) place_until += more;
        }
        // while Leonida's wheel is open RB is its next tab, not the marker tap
        const bool shortcut=markerTap.tick(raw_pad.buttons,markerInput && !wheel_open && !gta_list,now) || pick==2;
        if(wheel_open) run_pad.buttons=static_cast<uint16_t>(run_pad.buttons & ~kXRShoulder);
        if(markerInput && (markerTap.held || shortcut))
            run_pad.buttons=static_cast<uint16_t>(run_pad.buttons & ~kXRShoulder);
        const bool up = (pad.buttons & kXLShoulder) && (pad.buttons & kXDpadUp) && !(pm.mask & kXDpadUp);  // padmenu: not on a list page
        const bool jumpKey=rideclip::pressed(keys::marker);
        if(forge::spot.valid && !flight.on && !rideclip::handed_off &&
           ((allowFlight && jumpKey) || (markerInput && !bail::active() && (shortcut || (up&&!prev_up))))){
            const auto mark=forge::spot;
            auto& o=p.out;
            flight={};
            flight.on=flight.leaving=true;
            flight.az=flight.facing=mark.yaw;
            flight.tilt=-.2f;
            flight.origin=o.skater_position;
            o.board_position.x+=mark.x-flight.origin.x;
            o.board_position.y+=mark.y-flight.origin.y;
            o.board_position.z+=mark.z-flight.origin.z;
            o.skater_position={mark.x,mark.y,mark.z};
            flight.move(o,0);
            rideclip::visual=rideclip::capturing=false;
        }
        if (flight.on || p.skate == SkateState::off || skate_ui::menu_open() || rideclip::playing || gameOwns) {
            synth_until = 0;
        } else if ((shortcut || (up && !prev_up)) && !synth_until) {
            synth_until = now + static_cast<ULONGLONG>(p.cfg.goto_hold_ms);
            g_goto_teleported = false;
            LOGI("chord: LB + %s tap -> go to marker (runtime hold %d ms, phone guard %d, armed %d)",pick==2?"wheel":shortcut?"RB":"up",
                 p.cfg.goto_hold_ms,guardUp?1:0,arm?1:0);
        }
        prev_up = up;
        if (pad.buttons & kXLShoulder) run_pad.buttons = static_cast<uint16_t>(run_pad.buttons & ~kXDpadUp);  // up alone = gesture
        else run_pad.buttons = controls::without_gestures(run_pad.buttons, p.cfg.dpad_gestures);
        if (place_until && (now >= place_until || !markerInput || synth_until)) place_until = 0;
        if (place_until) run_pad.buttons = static_cast<uint16_t>(run_pad.buttons | kXLShoulder | kXDpadDown);
        if (synth_until) {
            if (g_goto_teleported || now >= synth_until) {
                LOGI("go-to marker: synthetic hold ended (%s)", g_goto_teleported ? "teleported" : "time out: no marker set?");
                synth_until = 0;
                g_goto_teleported = false;
            } else {
                run_pad.buttons = static_cast<uint16_t>(run_pad.buttons | kXLShoulder | kXDpadUp);
            }
        }
    }
    {  // 2026-12-09 quickmenu: hold LB while riding, face buttons = quick slots (quickmenu.cpp; Y = next page). The
       // pressed slot button is masked from Skate until released; boosts may add synthetic A taps or a right-stick flick.
        quickmenu::TickIn qi;
        {  // the right stick steers Leonida's wheel while it is open: no tricks from it until it is back in the middle (a
           // flick already under way finishes)
            static bool wheel_stick = false;
            const bool centred = std::abs(int(pad.right_x)) < 8000 && std::abs(int(pad.right_y)) < 8000;
            wheel_stick = !camera::g_yield.load() && (wheel_stick ? wheel_open || !centred : wheel_open && centred);
            if (wheel_stick) run_pad.right_x = run_pad.right_y = 0;
        }
        qi.buttons = static_cast<uint16_t>(pad.buttons & ~pm.mask);  // 2026-12-09 padmenu: list-page presses are the card's
        qi.riding = p.skate == SkateState::active && p.run.live();
        const char* st = p.out.state_utf8;
        qi.on_board = qi.riding && !life_off_board() && !bail::active() && std::strncmp(st, "Wipeout", 7) != 0 &&
                      std::strstr(st, "Bail") == nullptr && std::strncmp(st, "Biped", 5) != 0;
        qi.menu_open = skate_ui::menu_open() || skate_ui::pad_blocked(pad) || (pm.active && !pm.marker_page);
        qi.out = qi.riding ? &p.out : nullptr;
        qi.marker_only = pad_menu::on_phone();
        qi.mod = p.run.mod;
        qi.rt = p.run.live() ? p.run.rt : nullptr;
        const quickmenu::TickOut qo = quickmenu::tick(qi);
        run_pad.buttons = static_cast<uint16_t>((run_pad.buttons & ~qo.mask) | qo.add);
        if (qo.rs_override) run_pad.right_x = qo.rs_x, run_pad.right_y = qo.rs_y;
        {
        perf::Scope sc(perf::kCardio);
        cardio::moves(p.out.state_utf8[0] && g->life_have ? g->life.skate_state : 0u, p.out.skater_position.z);
        cardio::tick(!game_pause && !vise_open && !rideclip::playing, qi.on_board && !flight.on,
                     std::hypot(p.out.velocity.x, p.out.velocity.y), dt);
        }
        waypoint::tick(!game_pause && !vise_open && !rideclip::playing && !photo_guard::live.active, qi.riding && !flight.on);
        {  // other plugins and scripts share LB (Mod Wheel): tell them when the board comes out or goes away, and at load
            static int told = -1;
            const int out = p.skate != SkateState::off;
            if (out != told && p.host)
                vise::Host(p.host).emit_event("skate.state", out ? "{\"on\":true}" : "{\"on\":false}", VISE_EVENT_EMIT_DEFERRED);
            told = out;
            // The marker's two choices for the MODS tab of Leonida's wheel, while she rides or has the board in her hand. Sent again now and then: the
            // script may have been loaded again, and it forgets them when they stop coming.
            static int offered = 0;
            static ULONGLONG again = 0;
            const int offer = walk::in_hand() && walk::S().script ? 2 : (qi.riding && !flight.on) || walk::in_hand();
            if (p.host && (offer != offered || (offer && now >= again))) {
                vise::Host(p.host).emit_event("mod_wheel.extra",
                    offer == 2 ? "{\"owner\":\"skate\",\"items\":[{\"id\":\"skate_marker_place\",\"label\":\"Place marker\",\"mod\":\"Skate\"},"
                            "{\"id\":\"skate_marker_return\",\"label\":\"Return to marker\",\"mod\":\"Skate\"},"
                            "{\"id\":\"skate_board_weapon\",\"label\":\"Skateboard as weapon\",\"mod\":\"Skate\"}]}"
                    : offer ? "{\"owner\":\"skate\",\"items\":[{\"id\":\"skate_marker_place\",\"label\":\"Place marker\",\"mod\":\"Skate\"},"
                            "{\"id\":\"skate_marker_return\",\"label\":\"Return to marker\",\"mod\":\"Skate\"}]}"
                          : "{\"owner\":\"skate\",\"items\":[]}", VISE_EVENT_EMIT_DEFERRED);
                offered = offer, again = now + 4000;
            }
        }
        gun::beat_tick(qi.riding);  // 2026-12-10 review H1: tick/frame beat probe (before gun::tick)
        gun::tick(pad, run_pad, qi.riding && !qi.menu_open, qi.on_board);  // 2026-12-10 (user): gun mode
    }
    {
        const bool rides = p.skate == SkateState::active && p.run.live() && p.hold.held && !life_off_board() && !bail::active() && !flight.on &&
                           !rideclip::playing && !game_pause && !vise_open;
        static uint16_t pushes_with = kXA;
        if (const uint16_t b = run_pad.buttons & (kXA | kXX)) pushes_with = b;
        const bool hold = beat::tick(run_pad, rides, dt);
        const bool whole = tire::tick(run_pad, rides, beat::her.going(), beat::g_extra, dt, now);
        if ((hold || whole) && !(run_pad.buttons & kXLShoulder)) run_pad.buttons = static_cast<uint16_t>(run_pad.buttons | pushes_with);
    }
    {  // R3 held: look behind. Skate gets the button too: alone it does nothing with it on the board.
        static view::Behind behind;
        const bool may = p.skate == SkateState::active && p.run.live() && p.hold.held && !life_off_board() && !bail::active() && !flight.on &&
                         !rideclip::playing && !game_pause && !vise_open && !photo_guard::live.active && !rideclip::handed_off && !wheel_open && !gta_list && !pm.active &&
                         !skate_ui::menu_open() && !forge::wants_pad() && !camera::g_gun.load() && !camera::g_yield.load() &&
                         !camera::g_phone.load() && !camera::cinematic();
        const bool on = behind.tick(raw_pad.buttons, raw_pad.right_x, raw_pad.right_y, may, p.last_wall_dt);
        if (camera::g_behind.exchange(on) != on) LOGI("look behind: %s", on ? "on" : "off");
    }
    skaters::tick(now);
    {  // a drawn weapon or a mission that starts puts the board away. Being wanted never does.
        static stow::Watch watch;
        static const bool on_weapon = ini_num(p.ini_path, "stow_on_weapon", 1) != 0, on_mission = ini_num(p.ini_path, "stow_on_mission", 1) != 0;
        static ULONGLONG next = 0;
        static uint32_t seen = 0;
        static int logged = 0, mission_seen = -2;
        if (now >= next && (on_weapon || on_mission)) {
            next = now + 100;
            stow::In si;
            si.board_out = p.skate != SkateState::off || bail::active() || (walk::carrying() && !walk::stays());
            si.weapon_ok = on_weapon && p.skate == SkateState::active && !bail::active() && !camera::g_gun.load() && !wheel_open;  // on foot she carries both
            if (si.weapon_ok) {
                vise::NativeCall c;
                c.push_handle(player_ped());
                si.weapon = nat(gun::HELD_WEAPON, c, "GET_SELECTED_PED_WEAPON") ? c.return_u32(0) : 0;
                if (si.weapon && si.weapon != stow::kUnarmed && walk::uses_item(player_ped())) si.weapon = 0;  // a drink is no weapon
                if (si.weapon != seen && logged < 20) ++logged, LOGI("stow: weapon in hand 0x%08X -> 0x%08X", seen, si.weapon);
                seen = si.weapon;
            }
            if (on_mission) {
                vise::NativeCall c;  // VISE::_IS_MISSION_ACTIVE; asked quietly: an older VISE doesn't have it
                if (vise::Host(p.host).invoke_native(0x5649534553544F02ull, c) == VISE_OK) si.mission = c.return_bool(0) ? 1 : 0;
                if (si.mission != mission_seen) LOGI("stow: mission %s", si.mission < 0 ? "state not available" : si.mission ? "running" : "not running");
                mission_seen = si.mission;
                walk::g_mission = si.mission == 1;
            }
            if (const stow::Why why = watch.tick(si, now); why != stow::Why::none) {
                LOGI("stow: putting the board away: %s", why == stow::Why::weapon ? "she drew a weapon" : "a mission started");
                walk::g_stowed = true, walk::g_stowed_mission = why == stow::Why::mission;
                r |= kRStop;
            }
        }
    }
    {  // The user's stop while on the board: Skate's own dismount first, then the stop. A second stop does not wait.
        static step_off::Exit leaving;
        const uint32_t ss = p.life_have ? p.life.skate_state : 0;
        const bool ours = p.skate == SkateState::active && p.hold.held && p.life_have && p.life_session && !flight.on && !bail::active() &&
                          !photo_guard::live.active && !rideclip::handed_off && !rideclip::playing;
        const bool standing = p.life.phase == SV_LIFECYCLE_RELEASED || (p.life.board_possession == 1u && ss == 500u);
        if (stop_now || !ours || (r & (kRPark | kRHold | kRRelease))) leaving.cancel();
        else if (r & kRStop) {
            if (leaving.on) leaving.cancel();
            else if (p.cfg.stop_steps_off && !standing) {
                r &= ~kRStop;
                leaving.begin(now);
                LOGI("stop: on the board (%s): stepping off first", skate_state_name(ss));
            }
        }
        const step_off::Do act = leaving.tick({standing, ss >= 100u && ss <= 102u}, now);
        if (act == step_off::Do::stop) {
            r |= kRStop;
            LOGI("stop: %s", standing ? "off the board, board in hand" : "she did not get off in time, stopping anyway");
        } else if (act != step_off::Do::nothing) {
            const SvPad was = run_pad;
            run_pad = SvPad{};
            run_pad.connected = was.connected;
            run_pad.packet = was.packet;
            if (act == step_off::Do::press) run_pad.buttons = kXY;
        }
        stepping_off = leaving.on;
    }
    {
        walk::In wi;
        wi.pad = pad;
        wi.menus = vise_open || pm.active || skate_ui::menu_open() || skate_ui::pad_blocked(pad) || forge::wants_pad() || ui_gate::open();
        wi.screen = ui_gate::open() || (p.skate == SkateState::off && walk::on_phone(player_ped()));
        wi.on_board_now = on_board_now;
        wi.ride_ok = !stepping_off && !stop_now && !flight.on && !rideclip::playing && !rideclip::handed_off && !game_pause &&
                     !photo_guard::live.active && !camera::g_gun.load();
        walk::events_tick(game_pause || rideclip::playing || rideclip::handed_off || photo_guard::live.active || flight.on, now);
        walk::tick(wi, r, run_pad, now);
        walk::jump_tick(now);
        walk::hold_arm(now);
    }
    if (r & kRStatus) log_status();
    if (r & kRHold) {
        if (p.skate != SkateState::off) LOGW("hold: skating, ignored");
        else hold_player(false);
    }
    if (r & kRRelease) {
        if (p.skate != SkateState::off) stop_skating("menu release");
        else release_player("menu");
    }
    // 2026-12-09 lifecycle: the user's own start during the handoff is a remount, not an abort (vise.log 2026-12-09
    // bail #1 "aborted" at 7875 ms was this chord)
    if (r & kRStart) bail::cancel("the user started skating (LB + d-pad right / menu)", false);
    if (r & (kRStop | kRPark | kRHold)) bail::cancel("user stop / teleport / hold");  // 2026-12-09 bail handoff
    // Observe only user dismounts. Never intervene during bail, teleport or editor handoffs.
    static rideclip::PhoneRecovery recovery;
    static vise::NativeHandle recoveryPed{};
    const bool rescueKey=rideclip::pressed(keys::rescue);
    const bool manualRescue=rescueKey && focused_pad && !vise_open && !game_pause &&
        !photo_guard::live.active && !rideclip::handed_off && !forge::wants_pad() &&
        !skate_ui::park_busy() && !bail::active() && !audio_out::game_paused() && !ui_gate::open();
    if(manualRescue && p.skate!=SkateState::off) r|=kRStop;
    const bool dismount=(r&kRStop) && p.skate!=SkateState::off && p.hold.held &&
        same(p.hold.ped,player_ped()) && !photo_guard::live.active && !rideclip::handed_off;
    if (r & kRStop) stop_skating("menu", true);
    if(dismount || manualRescue){
        recoveryPed=player_ped();
        recovery.begin(now,manualRescue);
    }
    if(recovery.armed){
        const auto ped=player_ped();
        const bool safe=!(r&(kRStart|kRPark|kRHold)) && p.skate==SkateState::off &&
            !p.hold.held && !p.guard.wait && !bail::active() && !forge::wants_pad() &&
            !skate_ui::park_busy() && focused_pad && !vise_open && !audio_out::game_paused() &&
            same(ped,recoveryPed) && !blocked(ped) && !frozen(ped) &&
            !react::is_ragdoll(ped) && !react::getting_up(ped) &&
            !ent_bool(0xE2EB7E2EB1B8BA6Cull,ped,"_IS_CELL_CAM_ACTIVE_FOR_PED");
        if(safe && now-recovery.start<150)controls::suppress_phone();
        bool phoneOpen=false;
        if(safe && now>=recovery.due && !recovery.manual){
            phoneOpen=ent_bool(0x7D0DA88AD501AD08ull,ped,"IS_PED_RUNNING_MOBILE_PHONE_TASK") ||
                ent_bool(0x7030AF245D52AA90ull,ped,"_IS_PED_MOBILE_PHONE_ACTIVE");
        }
        const auto action=recovery.tick(now,safe,phoneOpen);
        if(action==rideclip::PhoneRecovery::cancel){
            controls::cancel_phone();
            LOGI("Phone: active on dismount, requested Cancel");
        } else if(action==rideclip::PhoneRecovery::reset){
            bool accepted=false;
            const bool called=react::request_ragdoll(ped,react::kRagdollRelax,16,16,accepted);
            LOGI("Phone: %s short ragdoll request, called=%d accepted=%d",
                recovery.manual?"rescue key":"still active after Cancel",int(called),int(accepted));
        } else if(!recovery.armed && recovery.sent && safe)
            LOGI("Phone: cleared after Cancel");
    }  // 2026-12-09 lifecycle: the user's stop = put away
    if (r & kRStart) start_skating("user");
    if (r & kRPark) {  // 0.5.0: Teleport: skate park
        LOGI("park: teleport requested");
        if (p.skate != SkateState::off) stop_skating("teleport: skate park");
        if (p.hold.held) release_player("teleport: skate park");
        p.guard.wait = false;  // 2026-12-11: no restart at the old spot while the teleport loads
        float to[3], th = 0;
        const bool coord = std::isfinite(tp_xyzh[0]);  // 2026-12-11 test bridge coordinates
        if (coord) std::copy(tp_xyzh, tp_xyzh + 3, to), th = tp_xyzh[3];
        const bool saved = coord || (tp_pick >= 0 && teleports::get(tp_pick, to, th));
        tp_pick = -1;
        tp_xyzh[0] = NAN;
        skate_ui::park_begin(player_ped(), p.cfg.ped_z_offset, saved ? to : nullptr, th);
    }
    {  // placed on the preloaded ground: build the Skate host world there, then start on the board (2026-12-11 user:
       // "when we teleport, i want to arrive in skate standing mode"); the park editor keeps the player on foot
        vise::Vec3 tp_ground{};
        if (skate_ui::park_tick(&tp_ground)) {
            if (std::exchange(g_foot_marker_trip, false)) foot_marker::put(player_ped(), foot_marker::to);  // not the roof above it
            else if (forge::active()) sample_begin("teleport");
            else world_wait_begin(tp_ground, "teleport");
        }
    }
    if (r & kRSkelProbe) skeleton_probe();
    if (r & kRPoseTest) pose_test_start();
    if (r & kRWatch) watch_start_req();
    watch_tick();
    pose_test_tick();

    {
        perf::Scope sc(perf::kSample);
        // Replay coordinates are historical. Do not start a new 65x65
        // terrain sample at the replay position.
        if(!rideclip::playing || p.smp.st==SampleState::probing)sample_tick();
    }
    hold_tick();
    {
        perf::Scope sc(perf::kStep);
        skate_tick(run_pad, dt);
    }
    walk::ghost_tick(dt);
    walk::go_on(dt, GetTickCount64());
    fall_guard_restart_tick();  // 0.6.0
    void_net_tick();
    bail::tick();               // 2026-12-09 bail handoff: ragdoll -> settle -> remount
    life_tick();                // 2026-12-09 lifecycle: state readback, logged on change
    camera::idle_tick(p.skate != SkateState::off);  // 2026-12-09 lifecycle: deferred DESTROY_CAM, vignette prewarm
    if (p.skate == SkateState::off && !bail::active()) board::prewarm();  // 2026-12-09 lifecycle: image + model
    {  // stage B body pose (pose.cpp): natives here, the rest in pose.cpp / the hook
        if (r & kRPoseHookTest) pose::request_test();
        const vise::NativeHandle pp = player_ped();
        gates::tick(p.skate == SkateState::active && p.hold.held && !bail::active() && same(p.hold.ped, pp), p.skate != SkateState::off, pp);
        pose::TickIn pin;
        pin.ped_lo = pp.lo;
        pin.ped_hi = pp.hi;
        pin.skating = p.skate == SkateState::active && p.run.live();
        pin.model = pin.skating ? entity_model(pp) : 0;
        if (!pin.model && p.skate == SkateState::off && pose::wants_model()) pin.model = entity_model(pp);  // 2026-12-09 transition: idle pre-warm
        pin.rt = p.run.live() ? p.run.rt : nullptr;
        pin.mod = p.run.mod;
        pin.presentation_flags = p.cfg.presentation_flags;
        if (r & kRCharReport) pose::request_report();
        pose::ReportIn rep;
        if (pose::report_pending()) {  // 0.7.1 "Character report (logged)": natives read here, the rest in pose.cpp
            if (!pin.model) pin.model = entity_model(pp);
            const vise::Vec3 o = coords(pp);
            rep.origin[0] = o.x, rep.origin[1] = o.y, rep.origin[2] = o.z;
            rep.origin_ok = std::isfinite(o.x + o.y + o.z);
            float gz = NAN;
            rep.ground_ok = rep.origin_ok && ground_probe(o.x, o.y, o.z + 1.0f, gz, nullptr) && std::isfinite(gz);
            rep.ground_z = rep.ground_ok ? gz : 0.0f;
            vise::NativeCall c;
            c.push_handle(pp);
            c.push_bool(true);
            rep.hag_ok = nat(nh::GET_ENTITY_HEIGHT_ABOVE_GROUND, c, "GET_ENTITY_HEIGHT_ABOVE_GROUND");
            rep.height_above_ground = rep.hag_ok ? c.return_f32(0) : 0.0f;
            rep.ped_z_offset = p.cfg.ped_z_offset;
            rep.skating = pin.skating;
            pin.report = &rep;
        }
        // 0.7.1: no pose publish on a stale output tick (its matrices are at the old place); the hook keeps the last
        // frame / the game's animation for that tick
        const int64_t lp0 = perf::now();
        if (!p.stale_now || pin.report) {
            perf::Scope sc(perf::kPose);
            pose::tick(pin);
        }
        if (pin.skating && p.skate == SkateState::active) {  // first person: her eyes, once her body has this tick's pose
            float at[3] = {0, 0, .65f}, up[3] = {0, 0, 1};
            const bool known = pose::head(at, up);
            camera::g_head_up.store(known ? up[2] : 1.0f);
            if (camera::wants_eyes()) {
                const vise::Vec3 o = coords(pp);
                const float h = heading_rad(pp), c = std::cos(h), s = std::sin(h), root[3] = {o.x, o.y, o.z};
                const float head[3] = {o.x + at[0] * c - at[1] * s, o.y + at[0] * s + at[1] * c, o.z + at[2]};
                const float top[3] = {up[0] * c - up[1] * s, up[0] * s + up[1] * c, up[2]};
                camera::eyes(root, head, top);
            }
            camera::Phone her;
            float at_[2][3], head_[3];
            if (camera::g_phone.load() || camera::g_phone_camera.load()) {
                static const char* const names[5] = {"SKEL_Head", "PH_L_Hand", "PH_R_Hand", "SKEL_L_Hand", "SKEL_R_Hand"};
                pose::StageBone b[5];
                uint32_t total = 0;
                pose::stage_bones(names, 5, b, total);
                if (b[0].target_ok || b[0].obj_ok) her.head = head_, std::memcpy(head_, b[0].target_ok ? b[0].target_world : b[0].obj_world, sizeof(head_));
                for (int h = 0; h < 2; ++h) {  // the hand as posed for this frame, the phone's place in it as last drawn
                    const pose::StageBone &prop = b[1 + h], &hand = b[3 + h];
                    if (!prop.obj_ok && !hand.obj_ok) continue;
                    for (int k = 0; k < 3; ++k)
                        at_[h][k] = (prop.obj_ok ? prop.obj_world[k] : hand.obj_world[k]) + (hand.obj_ok && hand.target_ok ? hand.target_world[k] - hand.obj_world[k] : 0);
                    her.hand[h] = at_[h];
                }
                her.heading = heading_rad(pp), her.turn = pose::phone_turn();
                her.drawn = ent_bool(0x272487E09EC3EA2Aull, pp, "IS_ENTITY_ON_SCREEN"), her.visible = ent_bool(0x805BFB3500369134ull, pp, "IS_ENTITY_VISIBLE");
                vise::NativeCall a;
                a.push_handle(pp);
                if (nat(0xB050D415E44AFE9Dull, a, "GET_ENTITY_ALPHA")) her.alpha = a.return_i32(0);
            }
            camera::phone_look(her);
            {
                static int gone = 0, tries = 0;
                if (!her.head) gone = tries = 0;
                else gone = her.drawn == 0 && camera::g_phone_task.load() ? gone + 1 : 0;
                if (gone >= 20 && tries < 4) {
                    gone = 0, ++tries, g_phone_unseen = true;
                    LOGI("phone while skating: the game does not draw her: placed with SET_ENTITY_COORDS (%d of 4)", tries);
                }
            }
        }
        const int64_t lp1 = perf::now();
        cloth::tick(pp, pin.skating);  // 0.8.8: diag + prop hide (PORT.md section 29)
        secmo::tick(pp, pin.skating);  // 2026-12-09 anim-review: per-stage diag (read-only, ini secmo_diag)
        ainj::tick(pin.skating);       // 2026-12-09 anim-inject: per-second anim-batch / placement diag
        garments::tick(pin.skating);   // 2026-12-09 garments: cloth job feed, [skate] garm: diag
    bonewatch::tick(pin.skating);  // 2026-12-09 bone watch (debug row only)
        lean_note(pin.skating, lp1 - lp0, perf::now() - lp1);  // 2026-12-09 lean: one cost line every 5 s
    }
    {  // live world collision
        if (r & kRWorldStats) {
            walls::log_stats("menu");
            fine::log_stats("menu");
            rails::log_stats("menu");
            orails::log_stats("menu");  // 2026-12-09 rail-editor
            edges::log_stats("menu");  // 2026-12-09 automesh
            dynamic::log_stats("menu");
        }
        const vise::NativeHandle wp = player_ped();
        const bool live = p.run.live();
        const bool skating = p.skate == SkateState::active && live;
        // 0.7.1: also while the fall guard waits for the world under its respawn spot
        const bool world_on =
            live && (p.skate != SkateState::off || p.cfg.auto_sample || p.guard.wait || bail::active());  // 2026-12-09 bail handoff: + bail
        rt_verbose_tick();  // 0.8.0: debug toggle (default off)
        world_coll_tick();  // 2026-12-09 (user): Debug body / deck collision switches
        cam_type_tick();    // 2026-12-10 (user): camera Low / High
        stance_tick();      // 2026-12-10 (user): regular / goofy
        push_poll();  // 2026-12-09 clearfast: a push whose clearance ran on the job thread
        if (world_on && indoors::tick(GetTickCount64())) push_host_world("fine");
        if (r & kRBake) bake::request_bake();
        if (r & kRBakeClear) bake::request_clear();
        if (r & kRWorldStats) bake::log_stats("menu");
        {  // 0.8.0 baked cells: load / unload around the player, run a bake
            perf::Scope sc(perf::kBake);
            const vise::Vec3 at = coords(wp);
            bake_clean::tick(at.x, at.y, bake::radius());  // 0.8.5: worker log, menu requests, reload of cleaned cells
            if (bake::tick(wp, at.x, at.y, at.z, p.skate == SkateState::active) && world_on) push_host_world("baked cells");
            {  // 2026-12-09 worldcache (PORT.md section 44): tiles in / out around the skater (read by a worker thread)
                float wx = at.x, wy = at.y, wz = at.z - p.cfg.ped_z_offset;
                if (skating && std::isfinite(p.out.skater_position.x + p.out.skater_position.y + p.out.skater_position.z))
                    wx = p.out.skater_position.x, wy = p.out.skater_position.y, wz = p.out.skater_position.z;
                if (r & kRWorldStats) wcache::log_stats("menu");
                if (wcache::tick(wx, wy, wz, world_on) && world_on) push_host_world("world cache");
            }
            // 2026-12-08 (PORT.md section 23): aim select, layer bakes, marks, the bake panel
            if (bake_tool::tick(wp, at.x, at.y, at.z, p.skate == SkateState::active) && world_on)
                push_host_world("baked layer");
        }
        const bool baking = bake::baking();
        // 2026-12-08: rails first (walls skip hits on emitted rails); 0.8.0: runtime verbose log off by default
        {
            perf::Scope sc(perf::kRails);
            // 2026-12-09 rail-editor: review marks, object_rails.json hot reload, object rails / collision
            if (orails::tick(wp, world_on) && world_on) push_host_world("object collision");
            aimmark::tick(wp, pad_menu::review_open());  // 2026-12-09 dynobj: Review page cursor, mark as solid
            if (rails::tick(wp, world_on, p.run.mod, live ? p.run.rt : nullptr)) push_host_world("rails");
        }
        {
            perf::Scope sc(perf::kWalls);
            if (walls::tick(wp, world_on) && !baking) push_host_world("walls");
        }
        // 0.6.0: fine local heightfield; frozen while the fall guard sees a fall. 0.7.1: also while the park teleport
        // still waits for collision (the 0.7.0 pass started then failed 2252 of 2304 cells). 0.8.0: paused by the A/B
        // switch and while baked cells cover its whole square; runs for a bake even on foot.
        {
            perf::Scope sc(perf::kFine);
            float fx0 = 0, fy0 = 0, fx1 = 0, fy1 = 0;
            const bool covered = !baking && fine::square(fx0, fy0, fx1, fy1) && bake::covers_square(fx0, fy0, fx1, fy1);
            if ((g_fine_probes.load() && !covered) || baking) {
                if (fine::tick(wp, world_on || baking,
                               !baking && ((p.guard.falling && p.skate != SkateState::off) || skate_ui::park_busy() ||
                                           bail::ragdolling())) &&  // 2026-12-09 bail handoff: no recentre on a flying ped
                    !baking)
                    push_host_world("fine");
            }
        }
        {  // 2026-12-09 ramps: menu ops, entity streaming / re-create; a changed collision set asks for a push
            float rqx = NAN, rqy = NAN;
            if (skating && std::isfinite(p.out.skater_position.x + p.out.skater_position.y)) {
                rqx = p.out.skater_position.x, rqy = p.out.skater_position.y;
            } else {
                const vise::Vec3 rat = coords(wp);
                rqx = rat.x, rqy = rat.y;
            }
            if (r & kRWorldStats) ramps::log_stats("menu");
            if (ramps::tick(wp, rqx, rqy) && world_on) push_host_world("ramps");
        }
        // 2026-12-09 automesh: second-pass edges over the fine lattice (default off: ini edges=0); after fine (its
        // newest lattice), its rails reach world_rails before the next rails tick
        if (edges::enabled()) {
            perf::Scope sc(perf::kRails);
            vise::Vec3 at{NAN, NAN, NAN};
            if (skating && std::isfinite(p.out.skater_position.x + p.out.skater_position.y + p.out.skater_position.z))
                at = {p.out.skater_position.x, p.out.skater_position.y, p.out.skater_position.z};
            else if (world_on)
                at = coords(wp);
            const float vx = skating ? p.out.velocity.x : 0.0f, vy = skating ? p.out.velocity.y : 0.0f;
            if (edges::tick(world_on && rails::enabled(), baking, at.x, at.y, at.z, vx, vy)) push_host_world("edges");
        }
        if (g_push_pending && GetTickCount64() >= g_push_last_ms + static_cast<ULONGLONG>(g_push_min_ms))
            push_host_world("deferred");
        perf::Scope sc_dyn(perf::kDynamic);
        react::set_skater(p.out.velocity, p.out.skater_position, skating);  // 2026-12-09 nativebump2: + position  // 2026-12-09 reactions: push direction / hit speed
        litter::set_board(p.out.skater_position, p.out.velocity, skating);
        dynamic::set_skater_velocity(skating ? p.out.velocity : SvVec3{NAN, NAN, NAN});  // 2026-12-09 vehicle-ragdoll
        if (!dynamic::tick(wp, skating, p.run.mod, live ? p.run.rt : nullptr)) {
            runtime_fault("sv_set_dynamic_bodies / sv_get_dynamic_hits / sv_get_dynamic_impulses");
            stop_skating("dynamic bodies call faulted");
        }
        if (dynamic::static_push_due(GetTickCount64())) push_host_world("movers");  // 2026-12-11 bridge-static (urgent: kFloor)
        react::tick(GetTickCount64());  // 2026-12-09 reactions: ragdoll waits, car flushes, readbacks
    }
    {
        perf::Scope sc(perf::kBoard);
        board::tick(p.skate == SkateState::active && p.run.live() ? (rideclip::visual ? &rideclip::display.out : &p.out) : walk::board_out(), p.run.mod,
                    p.run.live() ? p.run.rt : nullptr);
    }
    {
        perf::Scope sc(perf::kAudio);
        rideclip::soundtrack(rideclip::playing && (vise_open || game_pause || !rideclip::focused()));
        const bool riding = p.skate == SkateState::active && p.run.live();
        const SvOutput* loose = riding ? nullptr : walk::board_out();
        {  // ear plugs / headphones muffle the game's sounds, so Skate's too
            static ULONGLONG next = 0;
            static int was = -9;
            if ((riding || loose) && GetTickCount64() >= next) {
                next = GetTickCount64() + 1500;
                const int worn = over_her_ears();
                if (worn != was) LOGI("ears: Skate's sounds %s (%s)", worn > 0 ? "muffled" : "as they are",
                                      worn < 0 ? "her outfit could not be read" : worn & 1 ? "headphones or ear plugs on" : worn ? "headphones or ear plugs on, by tag" : "nothing over her ears");
                audio_out::set_muffled(worn > 0);
                was = worn;
            }
        }
        audio_out::Away away;
        away.on = loose || (riding && !rideclip::playing && walk::board_apart());
        away.body = !loose;
        if (loose) away.cam = walk::listener(away.x, away.y, away.z, away.yaw);
        if (audio_out::force_pull_heard()) {
            const vise::Vec3 her = coords(player_ped());
            away.her[0] = her.x, away.her[1] = her.y, away.her[2] = her.z;
            away.hers = std::isfinite(her.x + her.y + her.z) && walk::listener(away.ear[0], away.ear[1], away.ear[2], away.ear[3]);
        }
        audio_out::tick((!photo_guard::live.active && riding) || loose, p.run.live(), riding ? &p.out : loose, away);
    }
    {  // 0.7.0 d-pad legend (hud_overlay.cpp); the 0.5.0 hint box only when legend=hint or the overlay failed.
       // LB counts as released while the skate menu holds the pad (run_pad neutral); masked left / right still light.
        hud_overlay::LegendIn li;
        li.buttons = static_cast<uint16_t>(run_pad.buttons | (pad.buttons & lr_mask));
        li.riding = p.skate == SkateState::active && p.run.live();
        li.menu_open = skate_ui::menu_open();
        li.skate_on = p.skate != SkateState::off;  // 2026-12-09 cardstyle2: skate card vs wheel slot, d-pad sides
        li.board_out = li.skate_on || bail::active();
        li.start_left = pad_menu::start_left();
        li.marker_only = pad_menu::on_phone();
        if (hud_overlay::needs_state(li.buttons)) {
            li.paused = audio_out::game_paused();
            li.on_foot_ok = p.skate == SkateState::off && !p.hold.held && !skate_ui::park_busy() && !ui_gate::open() &&
                            blocked(player_ped()) == nullptr;
        }
        li.marker_dist = li.riding ? marker::distance_from(p.out.skater_position) : -1.0f;
        li.sonyKeys=rideprefs::icons==1 || (!rideprefs::icons && p.pad.sony);
        li.replayReady=can_replay && !rideclip::playing && rideclip::count>=2;
        li.flightReady=allowFlight && !flight.on;
        li.marker_places = marker::place_count();
        li.marker_doubtful = marker::last_place_doubtful();
        if(li.riding && forge::spot.valid){
            li.marker_dist=std::hypot(p.out.skater_position.x-forge::spot.x,p.out.skater_position.y-forge::spot.y);
            if(!li.marker_places)li.marker_places=1;
            li.marker_doubtful=false;
        }
        quickmenu::legend(li);  // 2026-12-09 quickmenu: page title + face slots above the d-pad rows
        pad_menu::legend(li);   // 2026-12-09 padmenu: the card (tabs, list page rows); off = the old legend
        forge::legend(li);      // 2026-12-09 forge: the editor's card replaces it while the editor runs
        if(flight.on && !vise_open && !game_pause && !li.card.on && !li.editor){
            auto& card=li.card;
            card.on=card.list=card.sticky=true;
            std::snprintf(card.title,sizeof(card.title),"NOCLIP    %s",flight.leaving?"Returning to board":li.sonyKeys?"R1 + R3   Resume":"RB + RS   Resume");
            std::snprintf(card.rows[0].text,sizeof(card.rows[0].text),li.sonyKeys?"LS Move   RS Look   L2 / R2 Down / Up":"LS Move   RS Look   LT / RT Down / Up");
            std::snprintf(card.rows[1].text,sizeof(card.rows[1].text),li.sonyKeys?"Hold Cross for speed":"Hold A for speed");
            card.nrows=2;
        }
        if(!vise_open && !rideclip::handed_off && rideclip::playing && rideclip::show && !li.card.on && !li.editor){
            auto& card=li.card;
            card.on=card.list=card.sticky=true;
            const float start=rideclip::buffer[rideclip::first()].time;
            const auto& track=rideclip::film;
            float duration=std::max(.001f,rideclip::buffer[rideclip::last()].time-start);
            card.playhead=(rideclip::cursor-start)/duration;
            card.markCount=track.n;
            for(int j=0;j<track.n;++j)card.marks[j]=(track.keys[j].t-start)/duration;
            const char* modes[]={"FOLLOW","FREE","TRIPOD","PATH"};
            std::snprintf(card.title,sizeof(card.title),"%s   %s    %.2f / %.1fs    %s  %.2fx",
                track.editing?"KEYS":"REPLAY",modes[track.mode],
                rideclip::cursor-start,rideclip::buffer[rideclip::last()].time-start,
                rideclip::scrubbing?"Seek":rideclip::paused ? "Paused" : "Play",rideclip::rate);
            const bool ps=rideprefs::icons==1 || (!rideprefs::icons && p.pad.sony);
            auto row=[&](const char* text,int face=0){
                if(card.nrows>=std::size(card.rows))return;
                auto& item=card.rows[card.nrows++];
                item.replay_button=static_cast<int8_t>(ps?face:-face);
                std::snprintf(item.text,48,"%s",text);
            };
            int here=track.match(rideclip::cursor);
            if(rideclip::pad.connected && !rideclip::keyboardUI){
                row(rideclip::paused?"Play":"Pause",1);
                row("Scrub back / forward",6);
                if(!track.editing) row("Edit keyframes",5);
                if(track.editing){
                    row(track.full?"Full - delete a key":here>=0?"Update this key":"Add keyframe",7);
                    if(here>=0 || track.undo)row(here>=0?"Delete key":"Undo delete",8);
                    if(track.n)row("Previous / next key",9);
                    if(track.mode==1)row("Hide HUD for D-pad framing",14);
                    row(here>=0?"Change key speed":"Add key with new speed",4);
                    if(track.n)row(track.mode==3?"Return to free camera":track.n>1?"Play path from start":"View saved camera",3);
                    if(track.n>1)row(track.curve==0?"Curve   Flow":track.curve==1?"Curve   Linear":"Curve   Ease",10);
                    if(track.n>1)row(track.track?"Track skater   On":"Track skater   Off",11);
                    std::snprintf(card.hint,sizeof(card.hint),"%d / 32 keys    %s    %s  Done",track.n,
                        here>=0?"On key":"Between keys",ps?"Circle":"B");
                }else{
                    row(track.active(rideclip::cursor)<0?"Playback speed":"Change active key speed",4);
                    row(track.mode==0?"Free camera":track.mode==1?"Tripod":track.mode==2 && track.n?"Keyframe path":"Follow skater",3);
                    row("Tap frame / hold to jog",12);
                    if(track.mode==1)row("Raise / lower camera",13);
                    if(track.mode==1 || track.mode==2)row("Zoom out / in",9);
                    row("Hide controls",14);
                    row("Exit replay",2);
                    std::snprintf(card.hint,sizeof(card.hint),"%s",track.mode==1?
                        "Left stick  Move     Right stick  Look":"Light pull for precision   Full pull 6x");
                }
            } else {
                const std::string rk=keys::name(keys::replay);
                char exitRow[48];
                std::snprintf(exitRow,sizeof(exitRow),"H    Hide HUD       %s    Exit",rk.c_str());
                row(rideclip::paused?"Space     Play        T     Speed":"Space     Pause      T     Speed");
                row("LMB       Drag timeline   /   Shift fine");
                row("Z  X       Step        Hold to jog");
                row("RMB       Look        MMB   Zoom");
                if(track.mode==1)row("WASD    Move       Q  E    Down / Up");
                if(track.editing){
                    row(here>=0?"R    Update key     F    Delete":track.undo?"R    Add key         F    Undo delete":"R    Add key");
                    if(track.n)row("1  3    Jump keys    V    Preview");
                    if(track.n>1)row(track.track?"G    Curve             Y    Tracking on":"G    Curve             Y    Tracking off");
                    row("Tab    Done           H    Hide HUD");
                    std::snprintf(card.hint,sizeof(card.hint),"%d / 32 keys    %s    %s    %s Exit",track.n,here>=0?"On key":"Between",track.curve==0?"Flow":track.curve==1?"Linear":"Ease",rk.c_str());
                } else {
                    row("C    Camera           Tab   Keyframes");
                    row(exitRow);
                    std::snprintf(card.hint,sizeof(card.hint),"Drag anywhere to scrub   /   Ctrl precise");
                }
            }
        }
        perf::Scope sc(perf::kLegend);
        skate_ui::hint_tick(hud_overlay::legend_tick(li));
    }
    {  // 2026-12-08 trick display (trick_hud.cpp): reads sv_get_score_state; the overlay thread draws it
        if (!p.run.live()) trick_hud::bind(nullptr, nullptr);
        const bool riding = p.skate == SkateState::active && p.run.live();
        trick_hud::tick(riding && !flight.on && !rideclip::playing && !photo_guard::live.active, riding && audio_out::game_paused());
    }
    view_tick(player_ped());  // 0.8.0 collision view (timed as kView)
    perf::tick_end();
    const bool riding = p.skate == SkateState::active && p.run.live();
    perf::Window w;
    const bool log = perf::due(&w);
    if (w.ticks) stats_second(w, riding);  // before perf_log_second (it takes the push counters' differences too)
    if (log) perf_log_second(riding);
}

void VISE_CALL on_tick(void*, double) {
    if (!g || !g->cfg.enabled) return;
    try {
        log_panel::drain_log();
        transition::tick_begin();  // 2026-12-09 transition
        tick_body();
        if (Runtime& r = g->run; r.start_pending_until && g->skate == SkateState::off) {  // 0.8.3 pending start
            SvOutput o{};
            const ULONGLONG now = GetTickCount64();
            if (now > r.start_pending_until) {
                r.start_pending_until = 0;
                LOGW("start: runtime not READY after 45 s (%s): start dropped", rt_status_text().c_str());
            } else if (rt_output(o) && o.status == SV_STATUS_READY) {
                r.start_pending_until = 0;
                LOGI("start: runtime READY: starting now");
                start_skating("pending start");
            } else if (o.status == SV_STATUS_ERROR) {
                r.start_pending_until = 0;
            }
        }
        transition::tick_end();  // 2026-12-09 transition
    } catch (...) {
        g->cfg.enabled = false;
        logf(VISE_LOG_ERROR, "C++ exception in tick: plugin switched off");
    }
}

// VISE 0.9.10 has 16 tick slots for all plugins together, but 128 script slots. A script runs right after the ticks, on
// the same thread, once per game frame as well.
void VISE_CALL tick_script(void*) {
    const vise::Host host(g->host);
    do on_tick(nullptr, 0.0);
    while (host.script_wait(0.0) == VISE_OK);
}

}  // namespace

namespace pad_menu {  // 2026-12-10 (user): the LB card's Debug "Fall mode" row
const char* wipeouts_name() { return kWipeNames[g_wipeouts.load()]; }
void wipeouts_next() { on_wipeouts_next(nullptr); }

const char* skater_name() { return skaters::book.cur < 0 ? "?" : skater::kNames[skaters::book.cur]; }
void skater_row(int row, char (&out)[48]) {
    const auto bar = [&](const char* name, const char* low, const char* high, int v) {
        char b[] = "-----------";
        b[std::clamp(v, 0, 10)] = '|';
        std::snprintf(out, sizeof(out), "%s  %s [%s] %s", name, low, b, high);
    };
    switch (row) {
        case 0: std::snprintf(out, sizeof(out), "Stance: %s  < >", camera::g_goofy.load() ? "Goofy" : "Regular"); break;
        case 1: std::snprintf(out, sizeof(out), "Posture: %s  < >", skaters::postures[skaters::posture]); break;
        case 2: std::snprintf(out, sizeof(out), "%s  < >", rideprefs::styles[rideprefs::style.load()]); break;
        case 3: bar("Trucks", "loose", "tight", skaters::trucks); break;
        default: bar("Wheels", "soft", "hard", skaters::wheels); break;
    }
}
void skater_step(int row, int delta) {
    switch (row) {
        case 0: camera::g_goofy.store(camera::g_goofy.load() ? 0 : 1); break;
        case 1: skaters::posture = (skaters::posture + delta + 4) % 4, skaters::send = true; break;
        case 2: rideprefs::style = (rideprefs::style.load() + static_cast<unsigned>(delta + 4)) % 4, rideprefs::dirty = true; break;
        case 3: skaters::trucks = std::clamp(skaters::trucks + delta, 0, 10), skaters::send = true; break;
        default: skaters::wheels = std::clamp(skaters::wheels + delta, 0, 10), skaters::send = true; break;
    }
}

// 2026-12-11 menu-cleanup: the skate menu's Settings (0), Debug > A/B switches (1), Debug > Logs and tools (2) rows:
// the callbacks the old VISE Menu pages used (atomics / tick-side requests only).
int ext_rows(int which, ExtRow* out, int max) {
    int n = 0;
    auto tog = [&](const char* t, bool (*get)(), void(VISE_CALL* fn)(void*, int32_t)) {
        if (n < max) out[n++] = {t, get, fn, nullptr, nullptr};
    };
    auto act = [&](const char* t, void(VISE_CALL* fn)(void*), void* user = nullptr) {
        if (n < max) out[n++] = {t, nullptr, nullptr, fn, user};
    };
    auto req = [&](const char* t, Req r) { act(t, &on_action, reinterpret_cast<void*>(static_cast<uintptr_t>(r))); };
    if (which == 0) {
        act("Instant replay / Return to ride", &rideprefs::replay);
        act(rideprefs::levels[rideprefs::difficulty.load()], &rideprefs::level);
        act(rideprefs::styles[rideprefs::style.load()], &rideprefs::change);
        act(rideprefs::grounds[rideprefs::ground.load()], &rideprefs::ground_next);
        tog("Unlimited airtime", &rideprefs::airtime, &rideprefs::air_toggle);
        tog("Audio: Skate 3 sounds", &audio_out::enabled, &audio_out::menu_toggle);
        tog("World: walls + cars/peds", [] { return walls::enabled() || dynamic::enabled(); }, &on_world_toggle);
        tog("Hit reactions: peds + cars", [] { return react::peds_on() || react::cars_on(); }, &react::menu_toggle);
        tog("Hide hat / props while skating", &cloth::hide_enabled, &cloth::menu_toggle);
        static const bool bail_row = bail::on();  // only when the ini has it on
        if (bail_row) tog("Falls: GTA ragdoll and get-up", &bail::on, &bail::menu_toggle);
    } else if (which == 1) {
        tog("Legend window", &hud_overlay::window_allowed, &on_legend_window_toggle);
        tog("Wall rays", &walls::rays, &on_walls_rays_toggle);
        tog("Fine ground probes", [] { return g_fine_probes.load(); }, &on_fine_probes_toggle);
        tog("Rails", &rails::enabled, &on_rails_toggle);
        tog("Rails: scan nearby props", &rails::props_scan_enabled, &rails::menu_props_toggle);
        tog("Cars / peds bodies", &dynamic::enabled, &on_dynamic_toggle);
        tog("Ped body shapes", &dynamic::ped_parts_enabled, &on_ped_parts_toggle);
        tog("Pose: skating pose", &pose::enabled, &on_pose_toggle);
        tog("Bake: use baked cells", &bake::enabled, &on_bake_toggle);
    } else {
        tog("Perf profile (logged)", &perf::enabled, &on_perf_toggle);
        tog("Runtime verbose log", [] { return g_rt_verbose.load(); }, &on_rt_verbose_toggle);
        tog("Log panel", &log_panel::enabled, &log_panel::menu_toggle);
        req("Status (logged)", kRStatus);
        req("World stats (logged)", kRWorldStats);
        req("Character report (logged)", kRCharReport);
        act("Rails: log nearest 5", &rails::menu_log_nearest);
        act("Rails: dump host world", &rails::menu_dump);
        act("Board (spawn / delete)", &board::menu_action);
        act("Delete all skate boards", &board::menu_delete_all);
    }
    return n;
}
}  // namespace pad_menu

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    try {
        vise::Host api(host);
        if (const auto st = api.check(); st != VISE_OK) return st;
        if (const auto st = vise::fill_info(info, "vise-skate", kVersion, "vise-skate contributors"); st != VISE_OK) return st;
        auto* p = new Plugin();
        p->host = host;
        g = p;
        const std::wstring dir = module_dir();
        const size_t slash = dir.find_last_of(L"\\/");
        p->bin_dir = slash == std::wstring::npos ? dir : dir.substr(0, slash);
        p->ini_path = dir + L"\\vise-skate.ini";
        rideprefs::load(p->ini_path.c_str());
        LOGI("%s", keys::load(p->ini_path).c_str());  // 2026-12-14 (user): [keys] in vise-skate.ini, read once here
        bool found = false;
        p->cfg = load_config(p->ini_path, p->bin_dir, found);
        native_ride::remember();
        skaters::init();
        pose::init(p->ini_path, dir + L"\\skate", [](bool warn, const char* t) {
            logf(warn ? VISE_LOG_WARN : VISE_LOG_INFO, "%s", t);
        });
        QueryPerformanceFrequency(&p->qpc_freq);
        LOGI("loaded %s (%s config): sampler %.0f m / %.2f m step / %u per tick, %zu controls, camera %d, pad %s, "
             "dt %s",
             kVersion, found ? "ini" : "default", p->cfg.sampler_size, p->cfg.sampler_step, p->cfg.sampler_budget,
             p->cfg.controls.size(), p->cfg.camera ? 1 : 0, p->cfg.pad_source.c_str(),
             p->cfg.dt_wall ? "wall" : "frame");
        if (!p->cfg.enabled) {
            LOGI("disabled in ini");
            return VISE_OK;
        }
        if (!api.has_natives()) {
            LOGW("host reports no 'natives' capability: nothing to do");
            p->cfg.enabled = false;
            return VISE_OK;
        }
        p->pad.init(p->cfg.pad_source);
        testbridge::init(host, p->ini_path);  // 2026-12-10: off unless ini test_bridge=1 (pipe worker, no natives)
        if (stats::init(skate_dir() + L"\\skate-stats.jsonl"))  // 2026-12-11 live stats (writer thread, no natives)
            LOGI("live stats: one record a second in plugins\\skate\\skate-stats.jsonl (tools/debug-view)");
        else
            LOGW("live stats: skate-stats.jsonl could not be opened (error %lu): off", GetLastError());
        // 2026-12-09 runtime-data: the game-derived tables (card thumbnails, ramp models, park rails) are files the
        // user's setup generates (plugins\skate\data\, ini data_dir), not compiled in. Read here, on the init thread,
        // before any module or the overlay thread reads them (a few MB: tens of ms); missing / invalid = empty tables.
        skate_data::load_all(skate_data::resolve_dir(dir, widen(ini_str(p->ini_path, "data_dir", "skate\\data"))),
                             [](bool warn, const char* t) { logf(warn ? VISE_LOG_WARN : VISE_LOG_INFO, "%s", t); });
        board::init(host, p->ini_path);
        walk::jump_init(p->ini_path, p->cfg.data_root);
        cardio::init(host, p->ini_path);
        cardio::init_strength(p->ini_path, skate_dir() + L"\\strength.ini");
        waypoint::init(host, p->ini_path);
        gates::init(host, p->ini_path);
        camera_rows::init(ini_str(p->ini_path, "camera_rows", "1") != "0");
        controls::init(host, p->ini_path);  // logs the final suppressed set
        camera::init(host, p->ini_path);
        walls::init(host, p->ini_path);    // 0.4.0, logs its config
        fine::init(host, p->ini_path);     // 0.6.0, logs its config
        fine::set_coarse_lookup(&coarse_ground_at);  // 0.7.1
        rails::init(host, p->ini_path);    // 2026-12-08, logs its config and the park table
        orails::init(host, p->ini_path, skate_dir());  // 2026-12-09 rail-editor, logs its config
        teleports::init(skate_dir());  // 2026-12-10 (user): teleports.txt + teleports_user.txt
        edges::init(host, p->ini_path);    // 2026-12-09 automesh, logs its config (default off)
        dynamic::init(host, p->ini_path);  // 0.4.0, logs its config
        aimmark::init(host, p->ini_path);  // 2026-12-09 dynobj: aim cursor + mark as solid
        react::init(host, p->ini_path);    // 2026-12-09 reactions, logs its config
        bail::init(p->ini_path);           // 2026-12-09 bail handoff, logs its config
        marker::init(host, p->ini_path);      // 0.5.0
        skate_ui::init(host, p->ini_path);    // 0.5.0
        cloth::init(host, p->ini_path);       // 0.8.8
        secmo::init(host, p->ini_path);       // 2026-12-09 anim-review
        ainj::init(host, p->ini_path);        // 2026-12-09 anim-inject
        garments::init(host, p->ini_path);    // 2026-12-09 garments (PORT.md section 46)
    bonewatch::init(host, p->ini_path);   // 2026-12-09 bone watch
        hud_overlay::init(host, p->ini_path);  // 0.7.0: legend window thread (no natives on it)
        quickmenu::init(host, p->ini_path);    // 2026-12-09 quickmenu
        pad_menu::init(host, p->ini_path);     // 2026-12-09 padmenu
        perf::init(host);                      // 0.8.0
        transition::init(host, p->ini_path);   // 2026-12-09 transition
        bake::init(host, p->ini_path, skate_dir());
        bake_tool::init(host, p->ini_path, skate_dir());  // 2026-12-08: + bake panel settings, marks.json
        bake::set_ground_lookup(&coarse_ground_at);
        wcache::init(host, p->ini_path, skate_dir());  // 2026-12-09 worldcache: logs its config, starts its reader
        g_push_min_ms = static_cast<int>(GetPrivateProfileIntW(L"skate", L"push_min_ms", 3000, p->ini_path.c_str()));
        g_push_min_ms = std::clamp(g_push_min_ms, 0, 5000);
        {  // 2026-12-10 wipeout modes (ini wipeouts, wipeouts_forgiving)
            wchar_t buf[256];
            GetPrivateProfileStringW(L"skate", L"wipeouts_forgiving", L"3,5,6,8,11,19", buf, 256, p->ini_path.c_str());
            for (wchar_t* s = buf; *s;) {
                wchar_t* end = nullptr;
                const long i = std::wcstol(s, &end, 10);
                if (end == s) break;
                if (i >= 0 && i < 34) g_wipe_forgiving |= 1ull << i;
                s = *end ? end + 1 : end;
            }
            GetPrivateProfileStringW(L"skate", L"wipeouts", L"forgiving", buf, 256, p->ini_path.c_str());
            g_wipeouts.store(_wcsicmp(buf, L"normal") == 0 ? 0 : _wcsicmp(buf, L"off") == 0 ? 2 : 1);
            wipeouts_apply();
        }
        cview::init(host, p->ini_path);                       // 0.8.5 (PORT.md section 27)
        bake_clean::init(host, p->ini_path, skate_dir());     // 0.8.5: logs its config
        ramps::init(host, p->ini_path, skate_dir());          // 2026-12-09 ramps: logs its config, reads ramps.json
        forge::init(host, p->ini_path);                       // 2026-12-09 forge: logs its config (after ramps)
        LOGI("0.8.5: push_min_ms %d; collision view: %s", g_push_min_ms, cview::legend().c_str());
        load_runtime(*p);  // LoadLibraryW + ABI check; sv_create only with data_root (no natives here)
        log_panel::init(host, p->ini_path);  // ini only; the overlay thread tails vise.log
        trick_hud::init(host, p->ini_path, p->cfg.data_root);  // ini + asset loader thread (no natives)
        if (p->run.live()) trick_hud::bind(p->run.mod, p->run.rt);
        audio_out::start(host, p->ini_path, p->bin_dir, p->run.mod, p->run.live() ? p->run.rt : nullptr);
        if (const vise_status_t es = api.subscribe_event("hurt_hit", &bail::on_hurt_hit, nullptr, &p->hurt_event); es != VISE_OK)
            LOGW("falls: no hurt_hit events (%s): a punch during a fall may count as the fall", vise_status_name(es));
        if (const vise_status_t es = api.subscribe_event("mod_wheel.extra_pick", &on_wheel_pick, nullptr, &p->wheel_event); es != VISE_OK)
            LOGW("marker: no mod_wheel events (%s): only LB + D-pad", vise_status_name(es));
        for (const auto& [name, fn, to] : {std::tuple{"skate.board_drop", &walk::on_board_drop, &p->drop_event}, std::tuple{"skate.board_stow", &walk::on_board_stow, &p->stow_event},
                                          std::tuple{"skate.weapon", &walk::on_weapon, &p->weapon_event}, std::tuple{"skate.board_take", &walk::on_board_take, &p->take_event},
                                          std::tuple{"skate.board_pick", &walk::on_board_pick, &p->pick_event}})
            if (const vise_status_t es = api.subscribe_event(name, fn, nullptr, to); es != VISE_OK)
                LOGW("walk: no %s events (%s): a skateboard dropped as a weapon stays the script's", name, vise_status_name(es));
        vise_status_t st = api.register_tick(&on_tick, nullptr, &p->tick);
        if (st == VISE_ERR_OUT_OF_MEMORY) {
            st = api.register_script(&tick_script, nullptr, &p->script);
            LOGW("VISE's tick slots are all taken by other plugins: running as a script instead (%s)", vise_status_name(st));
        }
        return st;
    } catch (...) {
        return VISE_ERR_INTERNAL;
    }
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    try {
        if (!g) return;
        Plugin* p = g;
        detach_menu();
        // 2026-12-09 audit: the tick goes first, so no tick can run against a subsystem already shut down.
        const vise_host_api_v1* h = host ? host : p->host;
        if (h && vise_handle_valid(p->tick)) vise::Host(h).unregister_tick(p->tick);
        if (h && vise_handle_valid(p->script)) vise::Host(h).unregister_script(p->script);
        for (const vise_handle_t e : {p->wheel_event, p->drop_event, p->stow_event, p->weapon_event, p->take_event, p->pick_event})
            if (h && vise_handle_valid(e)) vise::Host(h).unsubscribe_event(e);
        if (h && vise_handle_valid(p->hurt_event)) vise::Host(h).unsubscribe_event(p->hurt_event);
        editor_mouse::stop();
        native_ride::stop_writer();  // join the ini writer before the .asi can unload
        forge::shutdown();  // 2026-12-09 forge: logs if the editor was up (no natives at unload)
        ramps::shutdown();  // 2026-12-09 ramps: logs the entities left (no natives at unload)
        board::shutdown();
        camera::shutdown();
        skate_ui::shutdown();    // logs a list menu / hint left up (no natives at unload)
        hud_overlay::shutdown();  // 0.7.0: join the legend window thread
        testbridge::shutdown();   // 2026-12-10: join the pipe worker
        stats::shutdown();        // 2026-12-11 live stats: join the writer
        quickmenu::shutdown();    // 2026-12-09 quickmenu
        pad_menu::shutdown();     // 2026-12-09 padmenu
        bake_clean::shutdown();   // 0.8.5: join the cleanup worker (file IO only)
        trick_hud::bind(nullptr, nullptr);  // before sv_destroy; the overlay thread (its painter) is joined
        trick_hud::shutdown();
        skel::watch_shutdown();  // never leave debug registers set
        garments::shutdown();    // 2026-12-09 garments: restore the cloth job entry bytes
    bonewatch::shutdown();   // 2026-12-09 bone watch: worker joined (registers cleared), handler removed
        pose::shutdown();        // restore the pose writer's entry bytes
        if (p->hold.held) LOGW("unload with the player held: natives can't run here, the hold stays until a reload");
        audio_out::shutdown();  // join the feeder (it pulls from the runtime handle) before sv_destroy
        Runtime& r = p->run;
        if (r.rt && !r.faulted && r.destroy) {
            auto f = [&] { r.destroy(r.rt); };
            if (!guarded(f)) LOGW("sv_destroy faulted");
            r.rt = nullptr;
        }
        LOGI("unloaded");
        g = nullptr;
        delete p;
        // The runtime DLL stays loaded (its worker threads exit on their own once the job channel closes).
    } catch (...) {
    }
}
