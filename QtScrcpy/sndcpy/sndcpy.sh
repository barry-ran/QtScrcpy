#!/bin/bash

set -e

ADB="${QTSCRCPY_SNDCPY_ADB:-./adb}"
SNDCPY_APK=sndcpy.apk
SNDCPY_PORT="${2:-28200}"
device=()
if [[ -n ${1:-} ]]; then
    device=(-s "$1")
fi

state=$("$ADB" "${device[@]}" get-state)
if [[ $state != device ]]; then
    echo "ADB device is not ready." >&2
    exit 1
fi

installed=$("$ADB" "${device[@]}" shell pm path com.rom1v.sndcpy || true)
if [[ $installed != package:* ]]; then
    echo "Installing $SNDCPY_APK..."
    "$ADB" "${device[@]}" install -t -r -g "$SNDCPY_APK"
fi

if [[ ${3:-} == --install-only ]]; then
    exit 0
fi

if ! "$ADB" "${device[@]}" shell appops set com.rom1v.sndcpy PROJECT_MEDIA allow; then
    echo "Could not grant PROJECT_MEDIA. Check the phone for an audio capture prompt." >&2
fi
"$ADB" "${device[@]}" forward "tcp:$SNDCPY_PORT" localabstract:sndcpy

launch=$("$ADB" "${device[@]}" shell am start -S -W -n com.rom1v.sndcpy/.MainActivity) || {
    "$ADB" "${device[@]}" forward --remove "tcp:$SNDCPY_PORT" || true
    exit 1
}
printf '%s\n' "$launch"
if ! grep -q '^[[:space:]]*Status: ok[[:space:]]*$' <<< "$launch"; then
    "$ADB" "${device[@]}" forward --remove "tcp:$SNDCPY_PORT" || true
    exit 1
fi
