#!/usr/bin/env python3
"""Map the GPIO codes from the stock RG DS DTB to plumOS actions."""
from pathlib import Path
import re
import sys

root = Path(sys.argv[1])
p = root / "plat_linux.c"
source = p.read_text()
start = source.index("static const struct in_default_bind in_v90s_evdev_defbinds[]")
end = source.index("static const struct in_pdata in_v90s_evdev_platform_data", start)
mapping = {
    "BTN_EAST": "BTN_SOUTH", "BTN_SOUTH": "BTN_EAST",
    "BTN_NORTH": "BTN_NORTH", "BTN_WEST": "BTN_C",
    "BTN_TL": "BTN_WEST", "BTN_TR": "BTN_Z",
    "BTN_TL2": "BTN_SELECT", "BTN_TR2": "BTN_START",
    "BTN_SELECT": "BTN_TL", "BTN_START": "BTN_TR",
    "BTN_THUMBL": "BTN_TR2", "BTN_THUMBR": "BTN_MODE",
    "BTN_MODE": "BTN_TL2",
}
section = re.sub(r"/\* Bubble labels:[^\n]+\*/", "/* Anbernic RG DS GPIO buttons. */", source[start:end])
section = re.sub(
    r"(\{\s*)(BTN_[A-Z0-9_]+)(?=,)",
    lambda match: match[1] + mapping.get(match[2], match[2]),
    section,
)
p.write_text(source[:start] + section + source[end:])

# evdev axis codes do not have to start at ABS_X or be contiguous.
evdev = root / "libpicofe/linux/in_evdev.c"
source = evdev.read_text()
before = """				ret = ioctl(fd, EVIOCGABS(u), &ainfo);
				if (ret == -1)
					break;
				dist = ainfo.maximum - ainfo.minimum;
				if (dist != 0)
					dev->abs_mult[u] = IN_ABS_RANGE * 2 * 65536 / dist;"""
after = """				if (!ABSBITS_BIT(u) || ioctl(fd, EVIOCGABS(u), &ainfo) == -1)
					continue;
				dist = ainfo.maximum - ainfo.minimum;
				if (dist <= 0)
					continue;
				dev->abs_count = u + 1;
				dev->abs_mult[u] = IN_ABS_RANGE * 2 * 65536 / dist;"""
assert before in source
source = source.replace(before, after).replace("			dev->abs_count = u;\n", "")
source = source.replace("(unsigned int)axis_id >= MAX_ABS_DEVS)",
                        "(unsigned int)axis_id >= dev->abs_count || !dev->abs_mult[axis_id])")
source = source.replace("(ainfo.maximum + ainfo.minimum + 1) / 2",
                        "(ainfo.maximum + ainfo.minimum) / 2")
evdev.write_text(source)

p = root / "core.c"
source = p.read_text().replace("#include <fcntl.h>\n", "#include <fcntl.h>\n#include <linux/input.h>\n")
anchor = "\tif (port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0) {"
assert anchor in source
source = source.replace(anchor, """	if (port == 0 && device == RETRO_DEVICE_ANALOG &&
	    index <= RETRO_DEVICE_INDEX_ANALOG_RIGHT && id <= RETRO_DEVICE_ID_ANALOG_Y) {
		static const int axes[2][2] = {{ABS_Z, ABS_RX}, {ABS_RY, ABS_RZ}};
		for (int dev = 0; dev < IN_MAX_DEVS; dev++) {
			const char *name = in_get_dev_name(dev, 1, 1);
			int value;
			if (name && !strcmp(name, "ANBERNIC-rk3568-keys") &&
			    in_update_analog(dev, axes[index][id], &value) == 0) {
				if (value <= -IN_ABS_RANGE) return -32767;
				if (value >= IN_ABS_RANGE) return 32767;
				return value * 32767 / IN_ABS_RANGE;
			}
		}
		return 0;
	}
""" + anchor)
p.write_text(source)
