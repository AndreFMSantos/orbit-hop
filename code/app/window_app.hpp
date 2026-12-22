#pragma once
#include <string>

#include "session.hpp"

namespace ohop {

struct WindowOptions {
  std::string shader_dir;
  Session session;
  bool validate = false;
  int width = 1280, height = 720;
  std::string shot_path;   // non-empty: draw 10 frames, save the window contents (UI included) as PNG, exit
  bool sky = true;
  bool textures = true;
  bool watch_shaders = false;  // recompile and reload shaders when their sources change (needs the build-time glslc and source paths)
  bool hdr10 = false;       // HDR10 output (A2B10G10R10 in ST 2084) when the display offers it; SDR otherwise
  float hdr_peak = 1000;    // the display's peak luminance, nits (the highlight shoulder tends to it)
  bool mailbox = false;    // present mode MAILBOX instead of FIFO (needed when the compositor shows no frames, e.g. a locked screen)
  std::string ui_open;     // for --window-shot: "advanced", "travel", "hint" (just the first-start line), "hop" (a hop under way), "hop-help" (the same with its explanation), "whatif" (the card), "whatif-run" (Jupiter x100 running), "whatif-sun" (Sun x0.5 running), "whatif-io" (Io x100 running, Moons view)
  int force_w = 0, force_h = 0;  // > 0: render at exactly this size whatever the compositor makes of the window (layout checks at 1280x720, 2560x1440, 800x1200)
  float content_scale = 0;       // > 0: pretend the monitor has this content scale
  bool fit_view = true;          // fit the planet view into the space the UI bars leave free once they have a size (off with --dist, --view or --event)
  int stress_resizes = 0;  // > 0: no interaction; recreate the swapchain this many times with random sizes and report (selftest)
};

// Interactive window (orbit camera + ImGui panel), or the resize stress test. Returns a process exit code.
int run_window(const WindowOptions& o);

}  // namespace ohop
