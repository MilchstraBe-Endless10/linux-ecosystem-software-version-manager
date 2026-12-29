"""Run formal glass and vector-edge checks on a private, software-GL X display."""

import argparse
import os
from pathlib import Path
import signal
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True)
    parser.add_argument("--qml", required=True)
    parser.add_argument("--xvfb", required=True)
    parser.add_argument("--dbus", required=True)
    parser.add_argument("--capture-dir")
    args = parser.parse_args()
    os.umask(0o077)
    short_base = "/dev/shm" if os.access("/dev/shm", os.W_OK) else "/tmp"
    with tempfile.TemporaryDirectory(prefix="cosmos-glass-", dir=short_base) as temporary:
        root = Path(temporary)
        env = os.environ.copy()
        for key in list(env):
            if key.startswith("COSMOS_"):
                env.pop(key)
        for key in (
            "DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XAUTHORITY",
            "XDG_CURRENT_DESKTOP", "XDG_SESSION_DESKTOP", "DESKTOP_SESSION",
            "XDG_SESSION_TYPE", "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID",
            "DBUS_SESSION_BUS_ADDRESS", "DBUS_STARTER_ADDRESS", "DBUS_STARTER_BUS_TYPE",
            "HYPRLAND_INSTANCE_SIGNATURE", "SWAYSOCK", "GTK_MODULES", "GTK_PATH",
            "GIO_EXTRA_MODULES", "QSG_RHI_BACKEND", "QSG_RENDER_LOOP", "QT_OPENGL",
            "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_PLUGIN_PATH", "QML_IMPORT_PATH",
            "QML2_IMPORT_PATH", "QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS",
            "MESA_LOADER_DRIVER_OVERRIDE", "EGL_PLATFORM",
        ):
            env.pop(key, None)
        for key, name in (
            ("XDG_CONFIG_HOME", "config"), ("XDG_DATA_HOME", "data"),
            ("XDG_CACHE_HOME", "cache"), ("XDG_STATE_HOME", "state"),
            ("XDG_RUNTIME_DIR", "runtime"), ("TMPDIR", "tmp"),
        ):
            directory = root / name
            directory.mkdir(mode=0o700)
            env[key] = str(directory)
        env.update(
            QT_QPA_PLATFORM="xcb", QT_QPA_PLATFORMTHEME="generic",
            QT_QUICK_BACKEND="rhi", QSG_RHI_BACKEND="opengl", QT_OPENGL="software",
            LIBGL_ALWAYS_SOFTWARE="1", QT_XCB_GL_INTEGRATION="xcb_glx",
            QT_SCALE_FACTOR="1", QT_FORCE_STDERR_LOGGING="1",
            QT_QUICK_DIALOGS_NO_NATIVE="1", LP_NUM_THREADS="2",
            GTK_USE_PORTAL="0", GSETTINGS_BACKEND="memory", TZ="UTC",
            DBUS_SYSTEM_BUS_ADDRESS="unix:path=" + str(root / "no-system-bus.sock"),
            npm_config_offline="true", MISE_NO_INSTALL="1",
        )
        if args.capture_dir:
            capture = Path(args.capture_dir).resolve()
            capture.mkdir(mode=0o700, parents=True, exist_ok=True)
            if any((capture / name).exists() for name in (
                "rhi-glass-calibration.png", "rhi-glass-scene.png",
                "rhi-sidebar-calibration.png",
                "rhi-layout-dialog.png", "navigation-edge-coverage.png",
                "navigation-native-aa.png",
            )):
                raise FileExistsError("Refusing to replace a previous calibration capture")
            env["COSMOS_UI_CAPTURE_DIR"] = str(capture)
        bus_config = root / "session-bus.conf"
        bus_config.write_text(
            '<busconfig><type>session</type><listen>unix:tmpdir='
            + str(root / "runtime")
            + '</listen><auth>EXTERNAL</auth><policy context="default">'
            '<allow send_destination="*"/><allow receive_sender="*"/>'
            '<allow own="*"/></policy></busconfig>', encoding="utf-8"
        )
        # No service directories: this bus cannot activate host desktop services.
        command = [args.xvfb, "-a", "-s", "-screen 0 1672x941x24 -nolisten tcp",
                   args.dbus, "--config-file=" + str(bus_config), "--", args.binary,
                   "-input", args.qml]
        print("Private Xvfb/OpenGL shader regression; not a native GPU benchmark", flush=True)
        process = subprocess.Popen(command, env=env, start_new_session=True)
        try:
            return process.wait(timeout=50)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGTERM)
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait(timeout=2)
            return 124


if __name__ == "__main__":
    raise SystemExit(main())
