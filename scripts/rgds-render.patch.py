#!/usr/bin/env python3
"""Prepare the reference FE for the RGDS GPIO map and a bootloader-owned CRTC."""
from pathlib import Path
import sys

root = Path(sys.argv[1])

def replace(path, before, after):
    file = root / path
    text = file.read_text()
    if text.count(before) != 1:
        raise ValueError(f"reference changed in {file}: {before!r}")
    file.write_text(text.replace(before, after, 1))

replace("plumos_controller_ui.c", "  case BTN_WEST:\n  case KEY_LEFTALT:",
        "  case 306: /* BTN_C, physical Y on RG DS */\n  case KEY_LEFTALT:")
replace("plumos_controller_ui.c", "  case BTN_START:\n  case KEY_HOME:",
        "  case BTN_TR: /* RG DS Start */\n  case KEY_HOME:")
replace("plumos_controller_ui.c", "  case BTN_SELECT:\n    return ACTION_SELECT;",
        "  case BTN_TL: /* RG DS Select */\n    return ACTION_SELECT;")
replace("plumos_controller_ui.c", "  case BTN_MODE:\n  case BTN_TRIGGER_HAPPY1:",
        "  case BTN_TL2: /* RG DS Menu */\n  case BTN_TRIGGER_HAPPY1:")
for name in ("plumos_controller_ui.c", "plumos_fbdev_renderer.h"):
    file = root / name
    file.write_text(file.read_text().replace("RK3566", "RGDS"))
replace("plumos_fbdev_renderer.h",
        '''  if (!encoder || !encoder->crtc_id) {
    snprintf(error, error_size, "DRM display CRTC not found");
    goto out;
  }
  r->drm_crtc_id = encoder->crtc_id;''',
        '''  if (encoder && encoder->crtc_id) {
    r->drm_crtc_id = encoder->crtc_id;
  } else {
    for (int e = 0; e < connector->count_encoders && !r->drm_crtc_id; ++e) {
      drmModeEncoder *candidate =
          drmModeGetEncoder(r->drm_fd, connector->encoders[e]);
      if (!candidate) {
        continue;
      }
      for (int c = 0; c < resources->count_crtcs && c < 32; ++c) {
        if (!(candidate->possible_crtcs & (1U << c))) {
          continue;
        }
        drmModeCrtc *crtc = drmModeGetCrtc(r->drm_fd, resources->crtcs[c]);
        if (crtc && !crtc->mode_valid) {
          r->drm_crtc_id = crtc->crtc_id;
        }
        if (crtc) {
          drmModeFreeCrtc(crtc);
        }
        if (r->drm_crtc_id) {
          break;
        }
      }
      drmModeFreeEncoder(candidate);
    }
  }
  if (!r->drm_crtc_id) {
    snprintf(error, error_size, "DRM display CRTC not found");
    goto out;
  }''')
