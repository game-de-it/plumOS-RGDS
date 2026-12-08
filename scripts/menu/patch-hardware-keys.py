#!/usr/bin/env python3
"""Use the reference plumOS hardware-key service with RGDS input codes."""
from pathlib import Path
import sys


source = Path(sys.argv[1]).read_text()


def replace(before, after):
    global source
    if source.count(before) != 1:
        raise ValueError(f"Hardware key service anchor changed: {before!r}")
    source = source.replace(before, after, 1)


replace('event.code == BTN_START) {', 'event.code == BTN_TR) {')
replace('''*start_held && event.type == EV_KEY && event.value == 1 &&
               (event.code == BTN_DPAD_LEFT || event.code == BTN_DPAD_RIGHT)) {
      const char *action = event.code == BTN_DPAD_RIGHT ? "up" : "down";''',
        '''*start_held && event.type == EV_ABS && event.code == ABS_HAT0X &&
               event.value != 0) {
      const char *action = event.value > 0 ? "up" : "down";''')
replace('[--volume-only]', '[--no-power]')
replace('strcmp(argv[index], "--volume-only")', 'strcmp(argv[index], "--no-power")')
replace('!once && !power_done && pad_fd < 0', '!once && pad_fd < 0')
Path(sys.argv[2]).write_text(source)
