#!/usr/bin/env python3
"""Install the shared Performance runner and migrate older runtime seeds."""

from pathlib import Path
import shutil
import sys


bin_dir = Path(sys.argv[1]) / "bin"
scripts = Path(__file__).resolve().parent
shutil.copyfile(scripts / "plumos-performance-run", bin_dir / "plumos-performance-run")
(bin_dir / "plumos-performance-run").chmod(0o755)

for name in ("plumos-azahar-launch", "plumos-pocket-native-launch"):
    shutil.copyfile(scripts.parent / "3ds" / name, bin_dir / name)
    (bin_dir / name).chmod(0o755)

(bin_dir / "plumos-3ds-performance").unlink(missing_ok=True)
retroarch = bin_dir / "plumos-retroarch-launch"
legacy = '''if [ "$core_id" = azahar_malisx2 ]; then
    set -- "$PLUMOS_ROOT/bin/plumos-3ds-performance" "$@"
fi
'''
retroarch.write_text(retroarch.read_text().replace(legacy, "", 1))

control = bin_dir / "plumos-cpu-control"
text = control.read_text()
anchor = 'case "${1:-}" in\n  status) status ;;'
guard = '''# A Performance session owns the CPU governor across all nested launchers.
if [ "${PLUMOS_PERFORMANCE_ACTIVE:-0}" = 1 ]; then
  case "${1:-}" in
    apply) exit 0 ;;
    restore) rm -f "${2:-$DEFAULT_SNAPSHOT}"; exit ;;
  esac
fi

'''
if guard not in text:
    if text.count(anchor) != 1:
        raise ValueError(f"CPU control dispatch changed in {control}")
    control.write_text(text.replace(anchor, guard + anchor, 1))
