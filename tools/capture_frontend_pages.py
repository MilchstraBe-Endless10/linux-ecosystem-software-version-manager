#!/usr/bin/env python3
"""Capture the real Release executable in a private X server at three sizes."""

import argparse
import html
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


PAGES = {
    "workbench": "工作台",
    "software-list": "软件清单",
    "agents": "AI Agent / CLI",
    "updates": "更新任务",
    "sources": "来源与适配器",
    "insights": "系统洞察",
    "recovery": "故障恢复",
    "settings": "设置与偏好",
}
SIZES = ("1672x941", "1280x720", "900x600")
TITLE = "Cosmos-Frontend-Capture"
QML_PATH = Path("share/cosmos-software-version-manager/qml")
APP_NAME = "cosmos_software_version_manager"


def run_x11_worker(output, size, command):
    expected = {"workbench"} if "--visual-reference" in command else set(PAGES)
    captures = set()
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as app:
        for line in app.stdout:
            print(line, end="", flush=True)
            match = re.search(r"\[capture-frontend\] ([a-z-]+)$", line.rstrip())
            if not match or match[1] not in expected or match[1] in captures:
                continue
            route = match[1]
            target = output / f"{route}.png"
            if target.exists():
                raise FileExistsError(target)
            subprocess.run(["import", "-window", TITLE, str(target)], check=True, timeout=8)
            actual = subprocess.check_output(["identify", "-format", "%wx%h", str(target)], text=True)
            if actual != size:
                raise RuntimeError(f"{route} wrote {actual}, expected {size}")
            captures.add(route)
        if app.wait() != 0 or captures != expected:
            raise RuntimeError(f"Release exit {app.returncode}; captured {sorted(captures)}")


def stage_qml(qml, stage, verify_publishers, reference_home):
    stage.mkdir(parents=True)
    for path in qml.iterdir():
        if path.name != "Main.qml":
            (stage / path.name).symlink_to(path)
    source = (qml / "Main.qml").read_text()
    marker = "    Component.onCompleted: {\n        root.detailPanelOpen"
    if source.count(marker) != 1:
        raise RuntimeError("Main.qml startup marker changed")
    pages = json.dumps(list(PAGES.items())[:1] if reference_home else list(PAGES.items()), ensure_ascii=False)
    hook = f'''
    Timer {{
        interval: 850
        repeat: true
        running: pageIndex < routes.length
        property var routes: {pages}
        property int pageIndex: 0
        property bool routed: false
        property bool verifyingPublishers: {str(verify_publishers).lower()}
        property int publisherRequestIndex: 0
        function findButton(item, name) {{
            if (item.objectName === name)
                return item
            for (const child of item.children || []) {{
                const result = findButton(child, name)
                if (result)
                    return result
            }}
            return null
        }}
        onTriggered: {{
            if (!root.visualReferenceMode && (!softwareModel.completedRunId || softwareModel.scanRunning))
                return
            const route = routes[pageIndex]
            if (!routed) {{
                root.title = "{TITLE}"
                root.currentPageId = route[0]
                root.currentPageTitle = route[1]
                routed = true
            }} else {{
                if (route[0] === "agents" && verifyingPublishers) {{
                    const rows = softwareModel.agentCliInstances
                    const publishers = ["mnemon-dev/mnemon", "VeyraLux/Zamak", "anthropics/claude-code", "openai/codex"]
                    const targets = publishers.map(repository => rows.find(row => row.canReadPublisherRelease
                        && row.publisherRepositoryUri === "https://github.com/" + repository)).filter(row => !!row)
                    if (publisherRequestIndex < targets.length) {{
                        const row = targets[publisherRequestIndex]
                        if (agentCliPage.selectedInstanceId !== row.instanceId) {{
                            agentCliPage.chooseInstance(row.instanceId)
                            return
                        }}
                        const button = findButton(agentCliPage, "agentCliPublisherReleaseButton")
                        if (!button || !button.visible || !button.enabled)
                            return
                        button.clicked()
                        console.info("[publisher-request] " + row.publisherRepositoryUri + " via QML button")
                        ++publisherRequestIndex
                        return
                    }}
                    if (targets.some(row => row.publisherReleaseState === "running"))
                        return
                    for (const row of targets)
                        console.info("[publisher-result] " + JSON.stringify({{
                            repository: row.publisherRepositoryUri, installed: row.installedVersion,
                            state: row.publisherReleaseState, version: row.upstreamLatestVersion,
                            source: row.publisherReleaseUri, observedAt: row.publisherReleaseCheckedAt,
                            candidateStatus: row.candidateStatus
                        }}))
                    if (targets.length > 0)
                        agentCliPage.chooseInstance(targets[0].instanceId)
                }}
                if (route[0] === "insights" && evidencePage.resourceReading.observedAt)
                    console.info("[local-resources] " + JSON.stringify(evidencePage.resourceReading))
                console.info("[capture-frontend] " + route[0])
                routed = false
                ++pageIndex
            }}
        }}
    }}
'''
    (stage / "Main.qml").write_text(source.replace(marker, hook + marker, 1))


def capture(installation, output, size, verify_publishers, reference_home):
    output.mkdir(mode=0o700)
    with tempfile.TemporaryDirectory(prefix="cosmos-pages-", dir="/dev/shm") as directory:
        private = Path(directory)
        env = {key: value for key, value in os.environ.items() if not key.startswith("COSMOS_")}
        for key in ("DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XDG_CURRENT_DESKTOP",
                    "XDG_SESSION_DESKTOP", "DESKTOP_SESSION", "XDG_SESSION_TYPE", "SWAYSOCK",
                    "HYPRLAND_INSTANCE_SIGNATURE", "DBUS_SESSION_BUS_ADDRESS", "DBUS_STARTER_ADDRESS",
                    "DBUS_STARTER_BUS_TYPE", "QT_SCALE_FACTOR", "XAUTHORITY"):
            env.pop(key, None)
        data_home = Path(env.get("XDG_DATA_HOME", str(Path.home() / ".local/share")))
        env["XDG_DATA_DIRS"] = str(data_home) + ":" + env.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
        for key in ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "TMPDIR"):
            path = private / key
            path.mkdir(mode=0o700)
            env[key] = str(path)
        env.update(QT_QPA_PLATFORM="xcb", QT_QPA_PLATFORMTHEME="generic", QT_QUICK_BACKEND="software",
                   QT_FORCE_STDERR_LOGGING="1",
                   GTK_USE_PORTAL="0", GSETTINGS_BACKEND="memory", QT_QUICK_DIALOGS_NO_NATIVE="1",
                   MISE_OFFLINE="1", MISE_NO_INSTALL="1", MISE_DATA_DIR=str(data_home / "mise"),
                   npm_config_offline="true", DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={directory}/absent")
        config = Path(env["XDG_CONFIG_HOME"]) / "Cosmos/cosmos-software-version-manager"
        config.mkdir(parents=True, mode=0o700)
        (config / "update-check-policy.json").write_text(json.dumps({
            "schema_version": 3, "paused": True, "global": None, "categories": {},
            "sources": {}, "instances": {}, "runtime": {}, "source_limits": {},
        }))
        bus = private / "session.conf"
        bus.write_text('<busconfig><type>session</type><listen>unix:tmpdir=' + html.escape(directory)
                       + '</listen><auth>EXTERNAL</auth><policy context="default"><allow own="*"/>'
                       + '<allow send_destination="*"/><allow receive_sender="*"/></policy></busconfig>')
        stage = private / "stage"
        (stage / "bin").mkdir(parents=True)
        executable = stage / "bin" / APP_NAME
        shutil.copy2(installation / "bin" / APP_NAME, executable)
        stage_qml(installation / QML_PATH, stage / QML_PATH, verify_publishers, reference_home)
        with (output / "run.log").open("x") as log:
            command = ["dbus-run-session", "--config-file=" + str(bus), "--", "xvfb-run", "-a",
                            "-s", "-screen 0 1800x1080x24", sys.executable, str(Path(__file__).resolve()),
                            "--worker", str(output), size, str(executable), "--size", size,
                            "--duration", "45" if verify_publishers else "5" if reference_home else "34",
                            "--reduced-motion", "--exit-after-metrics", "--metrics", str(output / "metrics.json")]
            if reference_home:
                command.append("--visual-reference")
            subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=80, check=True)
        print(f"Captured {1 if reference_home else len(PAGES)} pages at {size}", flush=True)


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--worker":
        run_x11_worker(Path(sys.argv[2]), sys.argv[3], sys.argv[4:])
    else:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("installation", type=Path)
        parser.add_argument("output", type=Path)
        parser.add_argument("--size", choices=SIZES)
        mode = parser.add_mutually_exclusive_group()
        mode.add_argument("--verify-public-releases", action="store_true",
                          help="also invoke the production publisher lookup for known public GitHub projects once")
        mode.add_argument("--reference-home", action="store_true",
                          help="capture only the built-in homepage design fixture, without a local scan")
        args = parser.parse_args()
        os.umask(0o077)
        args.output.mkdir(parents=True, exist_ok=False)
        sizes = (args.size,) if args.size else SIZES[:1] if args.reference_home else SIZES
        for target_size in sizes:
            capture(args.installation.resolve(), args.output.resolve() / target_size, target_size,
                    args.verify_public_releases and target_size == SIZES[0], args.reference_home)
