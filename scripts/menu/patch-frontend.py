#!/usr/bin/env python3
"""Connect the reference frontend settings to the RGDS hardware and runtime."""
from pathlib import Path
import sys

path = Path(sys.argv[1]) / "plumos_controller_ui.c"
source = path.read_text()


def replace(before, after):
    global source
    if source.count(before) != 1:
        raise ValueError(f"Frontend menu anchor changed: {before!r}")
    source = source.replace(before, after)


replace("""static int runtime_uses_bubble_display(void) {
  return runtime_device_is_bubble() || runtime_device_is_rg353m();
}""", """static int runtime_device_is_rgds(void) {
  const char *device = getenv("PLUMOS_DEVICE_ID");
  return device && strcmp(device, "rgds") == 0;
}

static int runtime_uses_bubble_display(void) {
  return runtime_device_is_bubble() || runtime_device_is_rg353m() ||
         runtime_device_is_rgds();
}""")
replace("""  if (runtime_device_is_rg353m() && v90s_backlight_available) {""",
        """  if (runtime_device_is_rgds() && v90s_backlight_available) {
    copy_string(device->brightness_backend, sizeof(device->brightness_backend),
                "Rockchip DRM / dual DSI backlights");
  } else if (runtime_device_is_rg353m() && v90s_backlight_available) {""")
replace("""  if (runtime_device_is_mf()) {
    if (runtime_volume_control_path(volume_helper""",
        """  if (runtime_device_is_rgds()) {
    copy_string(device->volume_backend, sizeof(device->volume_backend),
                runtime_volume_backend_available() ? "RK817 ALSA DAC" : "ALSA DAC unavailable");
  } else if (runtime_device_is_mf()) {
    if (runtime_volume_control_path(volume_helper""")
replace('  if (runtime_device_is_rg353m()) default_gpu = "Mali-G52 / Rockchip DRM";',
        '  if (runtime_device_is_rg353m() || runtime_device_is_rgds())\n'
        '    default_gpu = "Mali-G52 / Rockchip DRM";')
replace('if (!runtime_device_is_rg353m()) {\n    return replace_json_key_value_atomic(ui->system_config_path, key, value);',
        'if (!runtime_device_is_rg353m() && !runtime_device_is_rgds()) {\n'
        '    return replace_json_key_value_atomic(ui->system_config_path, key, value);')
replace('if (runtime_device_is_rg353m()) {\n      ui->device.volume = rg353m_runtime_volume(ui->device.volume);',
        'if (runtime_device_is_rg353m() || runtime_device_is_rgds()) {\n'
        '      ui->device.volume = rg353m_runtime_volume(ui->device.volume);')
replace('if (runtime_device_is_rg353m() && strcmp(id, "system_volume") == 0) {',
        'if ((runtime_device_is_rg353m() || runtime_device_is_rgds()) && strcmp(id, "system_volume") == 0) {')
replace('''  if (needs_brightness && runtime_v90s_backlight_available()) {
    attempted = 1;
    if (!apply_runtime_v90s_brightness(device)) {''',
        '''  if (needs_brightness && runtime_v90s_backlight_available()) {
    attempted = 1;
    const int restored = runtime_device_is_rgds() && !id;
    if (!(restored ? run_display_control_command("restore", clamp_long(device->brightness, 1, 20), 1)
                   : apply_runtime_v90s_brightness(device))) {''')
replace('if (runtime_device_is_rg353m()) {\n    if (!run_volume_control_command(direction > 0 ? "up" : "down", 0, 0)) {',
        'if (runtime_device_is_rg353m() || runtime_device_is_rgds()) {\n'
        '    if (!run_volume_control_command(direction > 0 ? "up" : "down", 0, 0)) {')
replace('  if (!runtime_device_is_rg353m() || ui->screen != SCREEN_SETTINGS ||\n',
        '  if ((!runtime_device_is_rg353m() && !runtime_device_is_rgds()) ||\n'
        '      ui->screen != SCREEN_SETTINGS ||\n')
replace('''    if (!ui.rescue_network && !ui.power_overlay &&
        !runtime_device_is_mf()) {
      apply_device_runtime_settings(&ui.device, "system_brightness", NULL, 0);''',
        '''    if (!ui.rescue_network && !ui.power_overlay &&
        !runtime_device_is_mf()) {
      if (runtime_device_is_rgds())
        (void)run_display_control_command("restore", clamp_long(ui.device.brightness, 1, 20), 1);
      else
        apply_device_runtime_settings(&ui.device, "system_brightness", NULL, 0);''')
replace('if (runtime_device_is_rg353m() && strcmp(id, "system_brightness") == 0) {',
        'if ((runtime_device_is_rg353m() || runtime_device_is_rgds()) && strcmp(id, "system_brightness") == 0) {')
replace('    if (!power_only && !ui->power_overlay && runtime_device_is_rg353m()) {\n      if (ev.type == EV_SYN',
        '    if (!power_only && !ui->power_overlay && (runtime_device_is_rg353m() || runtime_device_is_rgds())) {\n'
        '      const int rgds = runtime_device_is_rgds();\n'
        '      if (ev.type == EV_SYN')
replace('      if (ev.type == EV_KEY && ev.code == BTN_START) {\n        if (ev.value == 1) {\n          ui->brightness_start_pending',
        '      if (ev.type == EV_KEY && ev.code == (rgds ? BTN_TR : BTN_START)) {\n'
        '        if (ev.value == 1) {\n          ui->brightness_start_pending')
replace('''      if (ev.type == EV_KEY && ev.value != 0 && ui->brightness_start_pending &&
          (ev.code == BTN_DPAD_LEFT || ev.code == BTN_DPAD_RIGHT)) {''',
        '''      if (ev.value != 0 && ui->brightness_start_pending &&
          (rgds ? (ev.type == EV_ABS && ev.code == ABS_HAT0X) :
                  (ev.type == EV_KEY && (ev.code == BTN_DPAD_LEFT || ev.code == BTN_DPAD_RIGHT)))) {''')

replace("""static void load_app_layer_metadata(struct ui_state *ui) {
  char path[PATH_MAX];""", """static const char *app_layer_root(const struct ui_state *ui) {
  const char *package = getenv("PLUMOS_RGDS_PACKAGE");
  return package && package[0] ? package : ui->plumos_root;
}

static void load_app_layer_metadata(struct ui_state *ui) {
  char path[PATH_MAX];""")
replace('join_path(path, sizeof(path), ui->plumos_root, "VERSION")',
        'join_path(path, sizeof(path), app_layer_root(ui), "VERSION")')
replace('join_path(path, sizeof(path), ui->plumos_root, "COMPAT_VENDOR")',
        'join_path(path, sizeof(path), app_layer_root(ui), "COMPAT_VENDOR")')
replace('ui->plumos_root, "VERSION") ||',
        'app_layer_root(ui), "VERSION") ||')
replace('                 "etc/plumos-system-version") ||',
        '                 "usr/lib/plumos-rgds/frontend/VERSION") ||')
replace('  set_status(ui, "Verifying latest plumOS-RGDS runtime update...");',
        '  set_status(ui, "Verifying the signed RGDS runtime in SD Updates...");')
replace("""      !append_string(cmd, sizeof(cmd), &pos,
                     " PLUMOS_USERDATA_ROOT=/storage/user"
                     " PLUMOS_BOOT_ROOT=/flash ") ||""", """      !append_string(cmd, sizeof(cmd), &pos, " PLUMOS_USERDATA_ROOT=") ||
      !append_shell_quoted(cmd, sizeof(cmd), &pos, ui->sdcard_root) ||
      !append_string(cmd, sizeof(cmd), &pos, " ") ||""")
replace('    set_status(ui, "No compatible signed update; see update log");',
        '    set_status(ui, "SD Updates: signed RGDS runtime needed. See update log.");')
replace("""      if (strcmp(entry->action, "internal:sd2-repair") == 0 &&
          !menu_entry_confirmation_ready(ui, entry)) {""",
        """      if (!menu_entry_confirmation_ready(ui, entry)) {""")

replace("""    copy_string(ui->device.audio_output, sizeof(ui->device.audio_output), raw);
    if (!run_volume_control_command""", """    copy_string(ui->device.audio_output, sizeof(ui->device.audio_output), raw);
    if (runtime_device_is_rgds() && !run_volume_control_command("route", 0, 0)) {
      set_status(ui, "audio output saved; ALSA route failed");
      return 1;
    }
    if (!run_volume_control_command""")

replace('''  if (!plumos_fbdev_drm_set_connector_property(&ui->fbdev_renderer, property,
                                                runtime_value) ||''', '''  if (runtime_device_is_rgds()) {
    int fd = ui->fbdev_renderer.drm_fd;
    drmModeRes *resources = drmModeGetResources(fd);
    int updated = 0;
    int ok = 1;
    if (!resources) return 0;
    for (int i = 0; i < resources->count_connectors; ++i) {
      drmModeConnector *connector = drmModeGetConnector(fd, resources->connectors[i]);
      if (!connector) continue;
      if (connector->connection == DRM_MODE_CONNECTED &&
          connector->connector_type == DRM_MODE_CONNECTOR_DSI) {
        uint64_t value = runtime_value;
        ok = plumos_fbdev_drm_connector_property(fd, connector->connector_id,
                                                  property, 1, &value) && ok;
        ++updated;
      }
      drmModeFreeConnector(connector);
    }
    drmModeFreeResources(resources);
    return updated == 2 && ok;
  }
  if (!plumos_fbdev_drm_set_connector_property(&ui->fbdev_renderer, property,
                                                runtime_value) ||''')

replace('Place the update archive in PLUMOS/updates.',
        'Place the signed runtime in SD Updates.')
replace('''  if (runtime_uses_bubble_display()) {
    add_unavailable_setting_entry(ui, "system_lid_suspend", "Lid Suspend");''',
        '''  if (runtime_device_is_rgds() && access("/sys/class/anbernic_misc/hallkey", R_OK) == 0) {
    add_bool_setting_entry(ui, "system_lid_suspend", "Lid Suspend",
                           device->lid_suspend_enabled);
  } else if (runtime_uses_bubble_display()) {
    add_unavailable_setting_entry(ui, "system_lid_suspend", "Lid Suspend");''')
replace('    ui_printf(ui, "8. Network: Run Wi-Fi and SSH rescue\\n");',
        '    ui_printf(ui, "8. Network Settings: Connect Wi-Fi and manage services\\n");')
replace('''    add_bool_setting_entry(ui, "network_adb_enabled", "ADB",
                           device->adb_service_running);
  }
}

static void add_network_information_entries''', '''    add_bool_setting_entry(ui, "network_adb_enabled", "ADB",
                           device->adb_service_running);
  }
  if (runtime_device_is_rgds()) {
    add_setting_entry(ui, "network_samba_login", "Samba Password", "A: Show");
  }
}

static void add_network_information_entries''')

replace('''  snprintf(status_message, sizeof(status_message), "%s %s failed",
           service, enable ? "start" : "stop");''', '''  if (WIFEXITED(rc) && WEXITSTATUS(rc) == 78) {
    set_status(ui, "SSH login is not configured in this system image.");
    return 1;
  }
  snprintf(status_message, sizeof(status_message), "%s %s failed",
           service, enable ? "start" : "stop");''')

replace('Port 22; SFTP depends on this service.',
        'Port 22. Default login: root / plumos.')
replace('SFTP uses SSH port 22; ON/OFF persists after reboot.',
        'Port 22 with SSH enabled, or port 2222. Same login as SSH.')
replace('SFTP uses the SSH service on port 22.',
        'SFTP can also run independently on port 2222.')
replace('Share is SDCARD; ON/OFF persists after reboot.',
        'Share is SDCARD. Use root and view Samba Password here.')
replace('Home is /storage; ON/OFF persists after reboot.',
        'Read-only access to the SD card; ON/OFF persists after reboot.')
replace('FTP home is /storage.', 'FTP opens the SD card read-only.')
replace('Changes apply after reboot to avoid the MF vendor USB hang.',
        'Changes to USB ADB apply at the next boot.')

replace('''  if (ui->screen == SCREEN_SETTINGS) {
    if (handle_brightness_test_action''', '''  if (ui->screen == SCREEN_SETTINGS) {
    if (ui->settings_category == SETTINGS_CATEGORY_NETWORK_SERVICE &&
        ui->settings_cursor < ui->setting_count) {
      struct setting_entry *entry = &ui->setting_entries[ui->settings_cursor];
      if (strcmp(entry->id, "network_samba_login") == 0) {
        if (action == ACTION_A && strcmp(entry->value, "A: Show") == 0) {
          char file[PATH_MAX];
          if (!join_path(file, sizeof(file), ui->plumos_root,
                         "config/network/samba-client-password") ||
              !read_first_line_file(file, entry->value, sizeof(entry->value))) {
            copy_string(entry->value, sizeof(entry->value), "A: Show");
            set_status(ui, "The generated password appears here after enabling Samba.");
          } else {
            set_status(ui, "Username: root. Press A again to hide.");
          }
          return;
        }
        copy_string(entry->value, sizeof(entry->value), "A: Show");
        if (action == ACTION_A) {
          set_status(ui, "");
          return;
        }
      }
    }
    if (handle_brightness_test_action''')

path.write_text(source)
