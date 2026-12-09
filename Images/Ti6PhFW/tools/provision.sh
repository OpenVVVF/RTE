#!/usr/bin/env bash
set -euo pipefail

CGT_VERSION="25.11.1.LTS"
CGT_ARCHIVE="ti_cgt_c2000_${CGT_VERSION}_linux-x64_installer.bin"
CGT_URL="https://dr-download.ti.com/software-development/ide-configuration-compiler-or-debugger/MD-xqxJ05PLfM/${CGT_VERSION}/${CGT_ARCHIVE}"
CGT_SHA256="2f3a978e24a53279c9796ad374c32b530fc58fd085fd71288597846fe169c821"
SDK_COMMIT="699b8c6aa190cf7430a36bdcf7f5b1ea2e928063"
SDK_URL="https://github.com/TexasInstruments/c2000ware-core-sdk.git"

CACHE_DIR=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --cache-dir)
            CACHE_DIR="$2"
            shift 2
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done
if [[ -z "$CACHE_DIR" ]]; then
    echo "Usage: provision.sh --cache-dir <directory>" >&2
    exit 1
fi
if [[ "$(uname -s)" != "Linux" || "$(uname -m)" != "x86_64" ]]; then
    echo "Automatic TI C2000 provisioning currently supports Linux x86_64 only." >&2
    exit 1
fi
for tool in curl git sha256sum flock; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Required provisioning tool not found: $tool" >&2
        exit 1
    fi
done

CGT_DIR="${CACHE_DIR}/ti-cgt-c2000_${CGT_VERSION}"
SDK_DIR="${CACHE_DIR}/c2000ware-core-sdk-${SDK_COMMIT}"
DOWNLOAD_DIR="${CACHE_DIR}/downloads"
mkdir -p "$CACHE_DIR" "$DOWNLOAD_DIR"

exec 9>"${CACHE_DIR}/.ti-6ph-provision.lock"
flock 9

if [[ ! -x "${CGT_DIR}/bin/cl2000" ]]; then
    ARCHIVE="${DOWNLOAD_DIR}/${CGT_ARCHIVE}"
    if [[ ! -f "$ARCHIVE" ]] || ! printf '%s  %s\n' "$CGT_SHA256" "$ARCHIVE" | sha256sum -c - >/dev/null 2>&1; then
        echo "Downloading TI C2000 CGT ${CGT_VERSION} ..."
        curl -fL --retry 3 --progress-bar -o "${ARCHIVE}.tmp" "$CGT_URL"
        mv "${ARCHIVE}.tmp" "$ARCHIVE"
    fi
    printf '%s  %s\n' "$CGT_SHA256" "$ARCHIVE" | sha256sum -c -

    CGT_TMP="$(mktemp -d "${CACHE_DIR}/.ti-cgt.XXXXXX")"
    trap 'rm -rf "$CGT_TMP"' EXIT
    chmod +x "$ARCHIVE"
    "$ARCHIVE" --mode unattended --prefix "$CGT_TMP"
    CGT_INSTALL_ROOT="$CGT_TMP"
    if [[ ! -x "${CGT_INSTALL_ROOT}/bin/cl2000" ]]; then
        CGT_INSTALL_ROOT="${CGT_TMP}/ti-cgt-c2000_${CGT_VERSION}"
    fi
    if [[ ! -x "${CGT_INSTALL_ROOT}/bin/cl2000" ]]; then
        echo "TI installer completed without installing bin/cl2000" >&2
        exit 1
    fi
    rm -rf "$CGT_DIR"
    mv "$CGT_INSTALL_ROOT" "$CGT_DIR"
    rm -rf "$CGT_TMP"
    trap - EXIT
fi

if [[ ! -f "${SDK_DIR}/driverlib/f2837xd/driverlib/epwm.h" ]]; then
    echo "Fetching C2000Ware at ${SDK_COMMIT} (F2837xD files only) ..."
    SDK_TMP="$(mktemp -d "${CACHE_DIR}/.c2000ware.XXXXXX")"
    trap 'rm -rf "$SDK_TMP"' EXIT
    git -C "$SDK_TMP" init --quiet
    git -C "$SDK_TMP" remote add origin "$SDK_URL"
    git -C "$SDK_TMP" sparse-checkout init --cone
    git -C "$SDK_TMP" sparse-checkout set \
        driverlib/f2837xd/driverlib \
        device_support/f2837xd/common \
        device_support/f2837xd/headers
    git -C "$SDK_TMP" fetch --quiet --depth 1 origin "$SDK_COMMIT"
    git -C "$SDK_TMP" checkout --quiet --detach FETCH_HEAD
    if [[ "$(git -C "$SDK_TMP" rev-parse HEAD)" != "$SDK_COMMIT" ]]; then
        echo "C2000Ware commit verification failed" >&2
        exit 1
    fi
    rm -rf "$SDK_DIR"
    mv "$SDK_TMP" "$SDK_DIR"
    trap - EXIT
fi

echo "TI C2000 CGT: ${CGT_DIR}"
echo "C2000Ware:   ${SDK_DIR}"
