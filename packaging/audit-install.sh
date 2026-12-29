#!/usr/bin/env bash
# Post-install permission and deployment audit for cosmos-software-version-manager.
# Run as a regular user after installing the package: packaging/audit-install.sh
set -uo pipefail

PKG=cosmos-software-version-manager
GUI=/usr/bin/cosmos_software_version_manager
WORKER=/usr/bin/pacman_update_worker
BROKER_DIR=/usr/libexec/cosmos-software-version-manager
BROKER=$BROKER_DIR/pacman_update_broker
SERVICE=/usr/share/dbus-1/system-services/org.cosmos.SoftwareVersionManager1.service
BUS_POLICY=/usr/share/dbus-1/system.d/org.cosmos.SoftwareVersionManager1.conf
POLKIT_ACTION=/usr/share/polkit-1/actions/org.cosmos.SoftwareVersionManager.policy
DESKTOP=/usr/share/applications/cosmos-software-version-manager.desktop
ICON=/usr/share/icons/hicolor/48x48/apps/cosmos-software-version-manager.png
QML_DIR=/usr/share/cosmos-software-version-manager/qml
ACTION_ID=org.cosmos.SoftwareVersionManager.system-update
BUS_NAME=org.cosmos.SoftwareVersionManager1

checks=0
failures=0
pass() { checks=$((checks + 1)); printf 'PASS  %s\n' "$*"; }
fail() { checks=$((checks + 1)); failures=$((failures + 1)); printf 'FAIL  %s\n' "$*"; }

expect_stat() {
    local path=$1 mode=$2 owner=$3 got
    if [ -L "$path" ]; then fail "$path is a symlink"; return; fi
    if [ ! -e "$path" ]; then fail "$path missing"; return; fi
    got=$(stat -c '%a %U:%G' "$path" 2>/dev/null)
    if [ "$got" = "$mode $owner" ]; then pass "$path $got"; else fail "$path $got (expected $mode $owner)"; fi
}

if pacman -Q "$PKG" >/dev/null 2>&1; then
    pass "package installed: $(pacman -Q "$PKG")"
else
    fail "package $PKG is not installed"
fi

expect_stat "$BROKER_DIR" 755 root:root
expect_stat "$GUI" 755 root:root
expect_stat "$WORKER" 755 root:root
expect_stat "$BROKER" 755 root:root
expect_stat "$SERVICE" 644 root:root
expect_stat "$BUS_POLICY" 644 root:root
expect_stat "$POLKIT_ACTION" 644 root:root
expect_stat "$DESKTOP" 644 root:root
expect_stat "$ICON" 644 root:root
expect_stat "$QML_DIR" 755 root:root
expect_stat "$QML_DIR/Main.qml" 644 root:root
expect_stat "$QML_DIR/logic.js" 644 root:root
expect_stat "/usr/bin/cosmos" 755 root:root

for path in "$GUI" "$WORKER" "$BROKER" "$SERVICE" "$BUS_POLICY" "$POLKIT_ACTION" "$DESKTOP" "$ICON" "$QML_DIR/Main.qml"; do
    if pacman -Qo "$path" >/dev/null 2>&1; then pass "owned by package: $path"; else fail "not owned by any package: $path"; fi
done

if pacman -Qlq "$PKG" >/dev/null 2>&1; then
    bad_prefix=0
    while IFS= read -r path; do
        case "$path" in
            /usr/|/usr/bin/|/usr/libexec/|/usr/share/|/usr/share/applications/) ;;
            /usr/share/icons/|/usr/share/icons/hicolor/|/usr/share/icons/hicolor/48x48/|/usr/share/icons/hicolor/48x48/apps/) ;;
            /usr/share/dbus-1/|/usr/share/dbus-1/system-services/|/usr/share/dbus-1/system.d/) ;;
            /usr/share/polkit-1/|/usr/share/polkit-1/actions/) ;;
            /usr/bin/cosmos|/usr/bin/cosmos_software_version_manager|/usr/bin/pacman_update_worker) ;;
            /usr/libexec/cosmos-software-version-manager/|/usr/libexec/cosmos-software-version-manager/*) ;;
            /usr/share/cosmos-software-version-manager/|/usr/share/cosmos-software-version-manager/*) ;;
            /usr/share/applications/cosmos-software-version-manager.desktop) ;;
            /usr/share/icons/hicolor/48x48/apps/cosmos-software-version-manager.png) ;;
            /usr/share/dbus-1/system-services/org.cosmos.SoftwareVersionManager1.service) ;;
            /usr/share/dbus-1/system.d/org.cosmos.SoftwareVersionManager1.conf) ;;
            /usr/share/polkit-1/actions/org.cosmos.SoftwareVersionManager.policy) ;;
            *) fail "unexpected package path: $path"; bad_prefix=1 ;;
        esac
    done < <(pacman -Qlq "$PKG")
    [ "$bad_prefix" -eq 0 ] && pass "package file list stays inside the expected deployment prefixes"
else
    fail "pacman -Ql failed"
fi

qkk_output=$(pacman -Qkk "$PKG" 2>&1)
if printf '%s' "$qkk_output" | grep -q ' 0 altered files$'; then
    pass "pacman -Qkk reports 0 altered files"
else
    fail "pacman -Qkk reported altered or missing package files: $(printf '%s' "$qkk_output" | tail -1)"
fi

if [ -n "$(find "$BROKER_DIR" "$QML_DIR" "$GUI" "$WORKER" -perm /6000 2>/dev/null)" ]; then
    fail "setuid/setgid bit found on installed product files"
else
    pass "no setuid/setgid bits on installed product files"
fi

if [ -n "$(find "$BROKER_DIR" "$QML_DIR" "$GUI" "$WORKER" -perm -0002 2>/dev/null)" ]; then
    fail "world-writable file found on installed product files"
else
    pass "no world-writable files on installed product files"
fi

if command -v getcap >/dev/null 2>&1; then
    if [ -n "$(getcap "$GUI" "$WORKER" "$BROKER" 2>/dev/null)" ]; then
        fail "file capabilities present on installed binaries: $(getcap "$GUI" "$WORKER" "$BROKER")"
    else
        pass "no file capabilities on installed binaries"
    fi
fi

if pacman -Qlq "$PKG" 2>/dev/null | grep -E 'fixture|_tests?$|test_provider|test_worker' | grep -q .; then
    fail "test or fixture artifact installed by package: $(pacman -Qlq "$PKG" | grep -E 'fixture|_tests?$|test_provider|test_worker' | head -3 | tr '\n' ' ')"
else
    pass "no test/fixture artifacts installed by package"
fi

if grep -qx "Exec=$BROKER" "$SERVICE" && grep -qx 'User=root' "$SERVICE" && grep -qx "Name=$BUS_NAME" "$SERVICE"; then
    pass "D-Bus service file activates $BROKER as root"
else
    fail "D-Bus service file differs from the staged Broker binary: $(tr '\n' ' ' < "$SERVICE")"
fi

if grep -q '<policy user="root">' "$BUS_POLICY" && grep -q "allow own=\"$BUS_NAME\"" "$BUS_POLICY" && ! grep -A3 '<policy context="default">' "$BUS_POLICY" | grep -q 'allow own='; then
    pass "D-Bus policy restricts ownership of $BUS_NAME to root"
else
    fail "D-Bus policy does not restrict ownership of $BUS_NAME to root"
fi

if grep -q "id=\"$ACTION_ID\"" "$POLKIT_ACTION" && grep -q '<allow_any>no</allow_any>' "$POLKIT_ACTION" && grep -q '<allow_active>auth_admin</allow_active>' "$POLKIT_ACTION"; then
    pass "Polkit action $ACTION_ID requires administrator authentication"
else
    fail "Polkit action $ACTION_ID is missing or not auth_admin"
fi

if "$GUI" --version >/dev/null 2>&1; then
    pass "CLI version probe: $("$GUI" --version 2>/dev/null | head -1)"
else
    fail "$GUI --version failed"
fi

tmp_root=$(mktemp -d /tmp/cosmos-install-audit-XXXXXX)
mkdir -p "$tmp_root/config" "$tmp_root/data" "$tmp_root/cache" "$tmp_root/runtime"
chmod 700 "$tmp_root/runtime"
if env -u DISPLAY -u WAYLAND_DISPLAY -u WAYLAND_SOCKET XDG_CONFIG_HOME="$tmp_root/config" XDG_DATA_HOME="$tmp_root/data" XDG_CACHE_HOME="$tmp_root/cache" XDG_RUNTIME_DIR="$tmp_root/runtime" QT_QPA_PLATFORM=offscreen "$GUI" --agent-cli status >"$tmp_root/status.json" 2>"$tmp_root/status.err"; then
    if python3 - "$tmp_root/status.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1]))
assert data.get("schema") == "cosmos.agent-cli.v1", data.get("schema")
assert "summary" in data and "instances" in data
PY
    then pass "CLI headless smoke: --agent-cli status returned cosmos.agent-cli.v1 JSON"
    else fail "CLI headless smoke: --agent-cli status output is not valid cosmos.agent-cli.v1 JSON"
    fi
else
    fail "CLI headless smoke: --agent-cli status failed: $(head -2 "$tmp_root/status.err" | tr '\n' ' ')"
fi
rm -rf "$tmp_root"

if command -v gdbus >/dev/null 2>&1; then
    probe=$(gdbus call --system --dest "$BUS_NAME" --object-path /org/cosmos/SoftwareVersionManager1 --method "$BUS_NAME.GetTaskStatus" 00000000-0000-0000-0000-000000000000 2>&1)
    if printf '%s' "$probe" | grep -q 'not_started'; then
        pass "system D-Bus activation probe answered GetTaskStatus"
    else
        fail "system D-Bus activation probe failed: $(printf '%s' "$probe" | head -1)"
    fi
fi

printf '\n%d checks, %d failures\n' "$checks" "$failures"
exit "$failures"
