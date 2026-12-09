#!/usr/bin/env python3
"""Adapt inherited frontend translations to the RGDS hardware and package."""

from pathlib import Path
import re
import sys


lang_dir = Path(sys.argv[1]) / "share/frontend/lang"
update_pattern = re.compile(r"^settings\.item\.system_update\.help[12]=.*$", re.MULTILINE)
device_pattern = re.compile("rk3566", re.IGNORECASE)

help_keys = (
    "system_brightness.help2",
    "system_lid_suspend.help2",
    "network_adb_enabled.help1",
    "network_adb_enabled.help2",
)
hardware_help = {
    "en": (
        "Adjusts the RGDS backlights in 20 steps.",
        "Open the lid to resume.",
        "ADB over a USB device-mode cable.",
        "Changes to USB ADB apply at the next boot.",
    ),
    "ja": (
        "RGDSのバックライトを20段階で調整します。",
        "ふたを開くと復帰します。",
        "USBケーブル経由のADB接続です。",
        "USB ADBの変更は次回起動時に反映されます。",
    ),
    "ch": (
        "RGDS 背光可分 20 级调节。",
        "打开盖子即可恢复。",
        "通过 USB 数据线使用 ADB。",
        "USB ADB 更改将在下次启动时生效。",
    ),
    "de": (
        "Regelt die RGDS-Hintergrundbeleuchtung in 20 Stufen.",
        "Beim Öffnen des Deckels wird der Betrieb fortgesetzt.",
        "ADB über ein USB-Datenkabel.",
        "USB-ADB-Änderungen gelten ab dem nächsten Start.",
    ),
    "fr": (
        "Règle le rétroéclairage de la RGDS sur 20 niveaux.",
        "Ouvrez le couvercle pour reprendre.",
        "ADB via un câble USB de données.",
        "Les changements USB ADB s’appliquent au prochain démarrage.",
    ),
    "pt": (
        "Ajusta a luz de fundo do RGDS em 20 níveis.",
        "Abra a tampa para retomar.",
        "ADB por cabo USB de dados.",
        "As alterações do ADB por USB valem na próxima inicialização.",
    ),
}


files = sorted(lang_dir.glob("*.lang"))
if not files:
    raise SystemExit(f"No frontend language files in {lang_dir}")
for path in files:
    original = path.read_text()
    updated = device_pattern.sub("RGDS", original)
    updated, count = update_pattern.subn(
        lambda match: match[0].replace("/storage/user/updates", "/storage/user/Updates"),
        updated,
    )
    if count != 2:
        raise SystemExit(f"Expected two System Update help entries in {path.name}, found {count}")
    for key, value in zip(help_keys, hardware_help.get(path.stem, ())):
        prefix = f"settings.item.{key}="
        updated = re.sub(
            rf"^{re.escape(prefix)}.*$", lambda _: prefix + value, updated, flags=re.MULTILINE
        )
    if updated != original:
        path.write_text(updated)
