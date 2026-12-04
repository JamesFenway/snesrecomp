#pragma once

/*
 * host_main.h — the framework's desktop host, as a linkable unit.
 *
 * A game repo's main.c is a thin shim: it fills in a SnesDesktopHostGame
 * (identity, and the hooks this particular title needs) and calls
 * snesrecomp_desktop_main(). Everything a port used to carry in its own
 * 2,000-line main.c -- the pre-boot launcher, ROM resolution and digest
 * checks, config.ini and keybinds.ini, the window and the SDL / OpenGL
 * presenters, audio, gamepads, the in-game save-state browser and rewind
 * filmstrip, the OSD, the pacing clock, crash handlers and the post-mortem
 * report, the scripted-input harness -- lives here, and reaches every port
 * by pulling. The same shape as snesrecomp_target_post_mortem() and the
 * other snesrecomp_target_* helpers, one level up: snesrecomp_target_desktop_host().
 *
 * Why a unit and not an include: tools/new_project copies its main.c template
 * into the new repo at scaffold time, so a fix to the template reached no
 * project that already existed. Two ports scaffolded a week apart from the
 * same framework had different hosts, and neither could get the other's
 * fixes without a hand merge. mmx23_host_main.inc solved the same problem
 * for the two Mega Man X hosts by being included into each, parameterized by
 * macros; this is that idea with a struct instead of macros, so a port can be
 * built against it without defining anything at all.
 *
 * Derived from SuperMetroidRecomp's src/main.c (2026-09), itself a descendant
 * of the MMX host, with what the new-project template had that it lacked:
 * mod packages, Generate & rebuild, the netplay barrier, --launcher /
 * --no-launcher, and the ROM-beside-the-exe resolution.
 *
 * The host DEFINES the following symbols the framework leaves to hosts, so a
 * shim must not: Die, RtlApuLock/RtlApuUnlock, g_spc_player, RtlDrawPpuFrame,
 * g_ws_active, g_ws_extra, g_new_ppu, MkDir, ChangeWindowScale. It does NOT
 * define debug_on_* (those belong with the trace build; see
 * host_contract.c in a scaffolded project).
 */

#include <stddef.h>
#include <stdint.h>
#include "display_aspect.h"

/* Compositor surfaces may be wider than the guest PPU's own line buffer. */
enum { kSnesDesktopMaxFrameWidth = 1024 };

#ifdef __cplusplus
extern "C" {
#endif

struct RtlGameInfo;
struct SpcPlayer;
struct RecompLauncherCModProvider;
struct RecompLauncherCGameInfo;

/* Per-frame numbers a game's after_run_frame hook may want. Wall-clock
 * figures are diagnostics only; nothing here samples or changes guest state. */
typedef struct SnesDesktopHostFrameStats {
  unsigned frame;            /* 1-based count of simulated frames so far */
  double run_seconds;        /* since the main loop started */
  double guest_seconds;      /* wall time RtlRunFrame took for this frame */
  int audio_output_rate;     /* device rate, 0 when audio is disabled */
} SnesDesktopHostFrameStats;

typedef struct SnesDesktopHostGame {
  /* ── Identity ─────────────────────────────────────────────────────────── */
  const char *display_name;      /* "Super Metroid" (report header, launcher) */
  const char *window_title;      /* NULL: "<display_name> (Recompiled)" */
  const char *launcher_title;    /* NULL: "<display_name> — Launcher" */
  const char *region;            /* "JPN" (launcher subtitle); NULL: none */
  const char *rom_file;          /* SNESRECOMP_ROM_FILE: a copy beside the exe
                                    is picked up without a prompt; NULL: skip */
  const char *expected_sha256_hex; /* 64 hex chars, or NULL/"" = cannot verify */
  const char *expected_crc32_hex;  /* 8 hex chars, or NULL/"" */
  const char *game_id;           /* mod-package target id; NULL: mods off */
  const char *build_version;     /* "dev" or the release stamp */
  const char *env_prefix;        /* "SM": SM_RUN_FRAMES etc. are honoured as
                                    fallbacks for SNESRECOMP_RUN_FRAMES; NULL:
                                    only the SNESRECOMP_ spellings */
  const char *sram_path;         /* "saves/save.srm" shows the launcher's
                                    SAVES panel; NULL: no battery SRAM */
  const char *default_config_ini;/* written when no config.ini exists; NULL:
                                    the framework's default text */
  const struct RtlGameInfo *game_info;  /* required */
  int num_players;               /* 1..8; 0 = 1 */
  int debug_port;                /* TCP debug server; 0 = 4377 */
  int widescreen_supported;      /* launcher: show the Widescreen controls */
  int msu1_supported;            /* launcher: show the MSU-1 panel */
  double simulation_hz;          /* 0 = NTSC (60.0988 Hz) */
  /* Guest-side polling that decides the default frame width. Left at 0 the
   * host presents 256x224. */
  int frame_width, frame_height;
  /* Use the runner's widened PPU field instead of a game-owned compositor. */
  int native_widescreen;
  /* F7/F8 menus, with legacy slot 7/8 loads moved to F11/F12. */
  int state_menu_hotkeys;
  int display_aspect_supported; /* expose the three SNES pixel-aspect choices */
  int shader_supported;        /* expose GLSL presets (OpenGL presenter) */

  /* ── Hooks. Every one is optional. ────────────────────────────────────── */

  /* Build the title's SPC player (audio upload interception); NULL leaves
   * g_spc_player NULL and the guest's own APU upload path untouched. */
  struct SpcPlayer *(*create_spc_player)(void);

  /* Launcher Mods page. When the project builds with mod packages
   * (SNESRECOMP_ENABLE_MODS) the framework's mod runtime provider is used
   * unless this returns one, in which case this one wins. */
  const struct RecompLauncherCModProvider *(*mods_provider)(void);

  /* After config.ini (+config.local.ini) is parsed and before the launcher
   * opens. Load per-title settings here. */
  void (*after_config)(void);
  /* The ROM bytes just read, before SnesInit. */
  void (*on_rom_loaded)(const uint8_t *rom, size_t size);
  /* The guest's timeline just jumped: reset, save-state load, an overlay
   * closed after freezing it. Presenters drop interpolation history here. */
  void (*on_reset)(void);
  /* Immediately before RtlRunFrame. */
  void (*before_run_frame)(void);
  /* Immediately after RtlRunFrame (guest state is at a frame boundary). */
  void (*after_run_frame)(const SnesDesktopHostFrameStats *stats);
  /* Return nonzero while the guest is in a phase whose wall-time debt the
   * pacing clock should PRESERVE (see host_clock.h). Default: never. */
  int (*keep_pacing_debt)(void);

  /* ── Presenter. All optional; the defaults present the PPU field as is. ── */

  /* Decide this frame's dimensions from the window's drawable size. */
  void (*prepare_frame)(int drawable_w, int drawable_h, int *frame_w, int *frame_h);
  /* Around the game's draw_ppu_frame (the raster). `field` is the PPU's
   * 256-wide ARGB output, pitch 256*4. */
  void (*begin_sim_frame)(unsigned number);
  void (*end_sim_frame)(const uint8_t *field, unsigned number);
  /* Compose the frame to present. Return nonzero after writing frame_w x
   * frame_h ARGB pixels into dst; return 0 to have the host copy the PPU
   * field. `alpha` interpolates between the last two simulated frames when
   * the presentation clock runs faster than the simulation (else 1). */
  int (*draw_frame)(uint8_t *dst, size_t pitch, const uint8_t *field,
                    int frame_w, int frame_h, double alpha);
  /* Presentation rate. Return 0 to present every simulated frame at the
   * simulation rate (the default). Return a rate to decouple presentation:
   * the host then re-presents the captured frame between simulated ones,
   * calling draw_frame with a fractional alpha. Called with the display's
   * refresh rate, or 0 when the host only asks whether decoupling is wanted
   * (before a window exists). */
  double (*presentation_hz)(double display_refresh);
  /* Window size at scale 1 for a frame of this width (default: 4:3 on 224). */
  int (*window_base_width)(int frame_w);
  int (*window_base_height)(void);
  /* Override presentation geometry in both SDL and OpenGL. Leave NULL to
   * use the configured SNES pixel aspect. Does not change guest geometry. */
  void (*compute_viewport)(int frame_w, int frame_h, int drawable_w, int drawable_h,
                           SnesDisplayViewport *viewport);

  /* ── Appended additively. Every field below is optional and zero means
   *    "exactly what this host did before the field existed". ──────────── */

  /* The launcher's aspect row, when this title's choices are not the three
   * SNES pixel aspects. A port that rasterizes its own field (F-Zero's
   * "Fit to window") owns the list and the meaning of the index; leave NULL
   * and display_aspect_supported keeps drawing 4:3 / 8:7 / 1:1 as before.
   * The chosen index reaches the port through after_config reading its own
   * store, or through g_config.display_aspect when these are NULL. */
  const char *const *aspect_labels;
  int num_aspect_labels;
  const char *aspect_setting_label;   /* NULL: "Display aspect" */
  const char *aspect_setting_help;    /* NULL: the SNES pixel-aspect text */

  /* SHA-1 digests that identify a good dump, for a title catalogued by SHA-1
   * rather than SHA-256. Purely additive to expected_sha256_hex: a port may
   * set either, both, or neither. Lowercase or uppercase hex, 40 chars. */
  const char *const *known_sha1_hex;
  int num_known_sha1;

  /* Offer the launcher's rewind rows (on/off, buffer depth, interval) and
   * persist them to config.ini [Rewind]. The runtime has always had rewind;
   * without this there is no way for a player to configure it, and
   * WriteConfigFile leaves any [Rewind] lines in the file untouched. The ring
   * holds whole-machine snapshots, so a port that wants it off out of the box
   * ships `[Rewind] Enabled = 0` in default_config_ini. */
  int rewind_settings;
  /* Opt in to hold-to-rewind: while [KeyMap] / [GamepadMap] RewindHold is
   * held (defaults Backspace and the left trigger, L2), the game plays
   * backwards through the rewind ring at 3x, silent, with a REWIND caption;
   * letting go plays on from the moment shown. Refused during netplay, like
   * the filmstrip. Zero keeps today's behaviour exactly. */
  int rewind_hold;
  /* Opt in to reopening the launcher mid-game: [KeyMap] OpenLauncher
   * (default Ctrl+L) or [Controller] LauncherGesture (default Select+L3)
   * freezes the guest and opens the full launcher over it. Settings that can
   * change live (display, audio volume, input, hotkeys, rewind, run-ahead)
   * apply on RESUME; a change that cannot (renderer, audio rate, mods, ROM)
   * restarts the game through a temporary save state, so the player resumes
   * exactly where they left off. Zero keeps today's behaviour exactly. */
  int in_game_launcher;
  /* Opt in to the in-game pause menu (snes_pause_menu.h): Select+Start on
   * the pad, or [KeyMap] PauseMenu (default Escape), freezes the guest under
   * RESUME / SAVE / LOAD / OPTIONS / BACK TO MENU / BACK TO LAUNCHER.
   * OPTIONS is listed only with in_game_launcher. BACK TO LAUNCHER reads
   * QUIT GAME unless SNESRECOMP_RETURN_TO is set (a front end started the
   * game); either way it is a normal quit. While on, Select and Start reach
   * the guest SNES_PAUSE_CHORD_FRAMES late, so the chord never leaks into
   * the game. Zero keeps today's behaviour exactly. */
  int pause_menu;
  /* BACK TO MENU resets the console and then runs the boot uncapped and
   * silent until this returns nonzero: the title's own title menu is up.
   * NULL = a plain reset at normal speed. Called after each frame while
   * skipping; it must only read guest state. */
  int (*title_menu_ready)(void);

  /* Optional title policy after the shared launcher has been seeded. */
  void (*configure_launcher)(struct RecompLauncherCGameInfo *info);
  /* Before a netplay launch commits mods. from_lobby distinguishes an
   * agreed room plan from direct/environment launch. Return 0 to refuse. */
  int (*prepare_netplay)(int from_lobby, char *reason, size_t reason_cap);
  /* Validate that required title plugins actually activated before linking. */
  int (*netplay_ready)(char *reason, size_t reason_cap);
  /* After the gameplay loop ends, before SDL resources are destroyed or a
   * relaunch begins. Stop title-owned workers here. No further frames run. */
  void (*on_shutdown)(void);
  /* Present at a multiple of the frame size (1..4; 0 or NULL = 1). Honoured
   * only with draw_frame, which is then asked for frame_w x frame_h already
   * multiplied by this scale (an HD Mode 7 surface, PpuBindMode7HdSurface).
   * Read once per present, so a port may change it between frames. Overlays,
   * thumbnails and rewind keep working at 1x from the PPU's own field. */
  int (*present_scale)(void);
  /* CONTINUE for a front end: the name of the stage the player is in
   * ("HOTH"), or NULL on the title, in the attract demo or anywhere a
   * resume makes no sense. Asked once at quit; when it names a stage the
   * host keeps that moment in saves/continue.sav + continue.bmp +
   * continue.ini, which a front end restores with --resume-state on a copy.
   * NULL keeps today's behaviour exactly. */
  const char *(*continue_label)(void);
} SnesDesktopHostGame;

/* The whole program. Returns the process exit code. */
int snesrecomp_desktop_main(const SnesDesktopHostGame *game, int argc, char **argv);

/* The last simulated frame's width, as decided by prepare_frame (256 by
 * default). For per-title code that composes against the current frame. */
int snesrecomp_desktop_frame_width(void);
int snesrecomp_desktop_frame_height(void);
void snesrecomp_desktop_set_widescreen(int enabled);

/* Ask the host to reset its pacing clock at the next opportunity (a title
 * that just changed its presentation settings). */
void snesrecomp_desktop_request_clock_reset(void);

/* Rumble on player 1's pad: low/high are the low- and high-frequency
 * motors (0..0xFFFF), ms how long (a new call replaces the one running;
 * 0, 0, 0 stops it). Nothing happens without a pad that can rumble, on a
 * run-ahead speculative frame, or when SNESRECOMP_RUMBLE=0. The title
 * decides when and how hard (it owns the setting); the host only drives
 * the motors. SNESRECOMP_RUMBLE_LOG=1 prints every request with the frame
 * (headless checks: works with no pad at all). Returns 1 when a pad took
 * it. */
int snesrecomp_desktop_rumble(uint16_t low, uint16_t high, uint32_t ms);

#ifdef __cplusplus
}
#endif
