#!/usr/bin/env python3
"""Keep the RG DS menu button independent of RetroArch's hotkey modifier."""

from pathlib import Path
import sys


source = Path(sys.argv[1]) / "input"


def replace(file, before, after):
    path = source / file
    text = path.read_text()
    if text.count(before) != 1:
        raise ValueError(f"RetroArch menu anchor changed in {path}")
    path.write_text(text.replace(before, after, 1))


replace("input_driver.h", "   INP_FLAG_MENU_PRESS_CANCEL        = (1 << 11)",
        "   INP_FLAG_MENU_PRESS_CANCEL        = (1 << 11),\n"
        "   INP_FLAG_RGDS_MENU_PRESS          = (1 << 12)")
replace("input_driver.h", "bool udev_joypad_builtin_fn_pressed(unsigned port);",
        "bool udev_joypad_builtin_fn_pressed(unsigned port);\n"
        "bool udev_joypad_rgds_menu_pressed(unsigned port);")
replace("drivers_joypad/udev_joypad.c", "static INLINE int16_t udev_compute_axis(",
        """bool udev_joypad_rgds_menu_pressed(unsigned port)
{
   return port < MAX_USERS && udev_pads[port].fd >= 0
      && udev_pads[port].builtin_fn_down
      && string_is_equal(udev_pads[port].ident, "ANBERNIC-rk3568-keys");
}

static INLINE int16_t udev_compute_axis(""")
replace("drivers_joypad/udev_joypad.c", "                  if (code == BTN_MODE)\n",
        "                  /* The stock RG DS driver reports RG as BTN_TL2. */\n"
        "                  if (code == (string_is_equal(pad->ident, \"ANBERNIC-rk3568-keys\")\n"
        "                              ? BTN_TL2 : BTN_MODE))\n")
replace("input_driver.c", "      bool other_pressed = input_keys_pressed_other_sources(input_st, i, p_new_state);",
        "      bool rgds_menu_pressed = false;\n"
        "      bool other_pressed = input_keys_pressed_other_sources(input_st, i, p_new_state);")
replace("input_driver.c", "         other_pressed = true;\n#endif\n\n      if (     bit_pressed",
        """         other_pressed = true;
      if (i == RARCH_MENU_TOGGLE && joypad == &udev_joypad
            && udev_joypad_rgds_menu_pressed(joy_idx))
         rgds_menu_pressed = other_pressed = true;
#endif

      if (     bit_pressed""")
replace("input_driver.c", "            if (!(input_st->flags & INP_FLAG_MENU_PRESS_PENDING))\n            {",
        "            if (rgds_menu_pressed)\n"
        "               input_st->flags |= INP_FLAG_RGDS_MENU_PRESS;\n"
        "            if (!(input_st->flags & INP_FLAG_MENU_PRESS_PENDING))\n            {")
replace("input_driver.c", "                  && !(input_st->flags & INP_FLAG_MENU_PRESS_CANCEL)\n",
        "                  && !(input_st->flags & (INP_FLAG_MENU_PRESS_CANCEL | INP_FLAG_RGDS_MENU_PRESS))\n")
replace("input_driver.c", "               input_st->flags &= ~(INP_FLAG_MENU_PRESS_PENDING | INP_FLAG_MENU_PRESS_CANCEL);",
        "               input_st->flags &= ~(INP_FLAG_MENU_PRESS_PENDING | INP_FLAG_MENU_PRESS_CANCEL\n"
        "                     | INP_FLAG_RGDS_MENU_PRESS);")
