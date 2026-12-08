#!/usr/bin/env python3
"""Attach the RGDS dual LCD and touch paths to the reference RetroArch build."""
from pathlib import Path
import shutil
import sys

root = Path(sys.argv[1])
here = Path(__file__).resolve().parent / "retroarch"

def replace(relative, before, after):
    path = root / relative
    content = path.read_text()
    if content.count(before) != 1:
        raise ValueError(f"Unexpected reference code in {path}: {before!r}")
    path.write_text(content.replace(before, after, 1))

video = "gfx/drivers/drm_gfx.c"
shutil.copy2(here / "rgds-ds-kms.h", root / "gfx/drivers")
# Put the structure declaration before drm_video, and functions after the
# corresponding prototypes. Opening is deferred until the first DS frame.
include = (here / "rgds-ds-kms.h").read_text()
structures, functions = include.split("static bool rgds_panel_plane", 1)
(root / "gfx/drivers/rgds-ds-kms.h").write_text("static bool rgds_panel_plane" + functions)
replace(video, "struct drm_video\n{", structures + "struct drm_video\n{\n   struct rgds_dual rgds_ds;")
replace(video, "static unsigned drm_internal_panel_rotation(",
        '#include "rgds-ds-kms.h"\n\nstatic unsigned drm_internal_panel_rotation(')
replace(video, "   if (   (width  != _drmvars->core_width)",
        """   if (!_drmvars->rgds_ds.attempted && frame && width == 256 && height == 384)
   {
      if (!rgds_dual_open(&_drmvars->rgds_ds) && getenv("PLUMOS_RGDS_DS_PANELS"))
         RARCH_WARN("[RGDS] Dual LCD scanout unavailable.\\n");
   }
   if (_drmvars->rgds_ds.enabled)
   {
#ifdef HAVE_MENU
      if (menu_is_alive)
         rgds_dual_hide(&_drmvars->rgds_ds);
      else
#endif
      if (_drmvars->rgb32 && width == 256 && height == 384 &&
          !(_drmvars->menu_active) &&
          rgds_dual_frame(&_drmvars->rgds_ds, frame, pitch))
         return true;
      if (width != 256 || height != 384)
         rgds_dual_hide(&_drmvars->rgds_ds);
   }

   if (   (width  != _drmvars->core_width)""")
replace(video, """      /* We tell only the plane we have to read from the main surface again */
      drm_plane_setup(_drmvars->main_surface);""",
        """      /* RGDS can present the DS frame without an ordinary main surface. */
      if (_drmvars->main_surface)
         drm_plane_setup(_drmvars->main_surface);""")
replace(video, """   if (!_drmvars)
      return;

   drm_surface_free(_drmvars, &_drmvars->main_surface);""",
        """   if (!_drmvars)
      return;

   rgds_dual_close(&_drmvars->rgds_ds);
   drm_surface_free(_drmvars, &_drmvars->main_surface);""")
path = root / video
path.write_text(path.read_text().replace("RK3566", "RGDS"))

touch = "input/drivers/udev_input.c"
shutil.copy2(here / "rgds-ds-touch.h", root / "input/drivers")
replace(touch, "static int16_t udev_input_state(",
        '#include "rgds-ds-touch.h"\n\nstatic int16_t udev_input_state(')
replace(touch, """   udev_input_device_t *pointer_dev = udev_get_pointer_port_dev(udev, port);
#endif

   switch (device)""",
        """   udev_input_device_t *pointer_dev = udev_get_pointer_port_dev(udev, port);
#endif
   int16_t touch_value;

   if (rgds_touch_state(port, device, idx, id, &touch_value))
      return touch_value;

   switch (device)""")
replace(touch, "static void udev_input_free(void *data)\n{\n   unsigned i;",
        "static void udev_input_free(void *data)\n{\n   unsigned i;\n   rgds_touch_close();")
