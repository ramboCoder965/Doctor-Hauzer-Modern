#!/usr/bin/env bash
# Standalone Steam Frame (SteamOS Linux ARM64) launcher for Doctor Hauzer VR.
# Runs offline with no PC connection, keeping saves and host preferences in per-user XDG paths.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BIN="${HAUZER_XR_BIN:-${ROOT_DIR}/build/steam-frame-arm64/hauzer_xr}"
DISC_DIR="${HAUZER_DISC_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/DoctorHauzer/disc}"
SAVE_DIR="${HAUZER_NVRAM_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/DoctorHauzer/nvram}"
PREFS_DIR="${HAUZER_PREFS_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/DoctorHauzer}"

mkdir -p "${SAVE_DIR}" "${PREFS_DIR}"

if [[ -f "${DISC_DIR}/launchme" ]]; then
  exec "${BIN}" --disc "${DISC_DIR}" --nvram "${SAVE_DIR}" --prefs "${PREFS_DIR}" "$@"
else
  echo "No imported disc found in ${DISC_DIR}; launching synthetic XR test pattern." >&2
  exec "${BIN}" --synthetic --nvram "${SAVE_DIR}" --prefs "${PREFS_DIR}" "$@"
fi
