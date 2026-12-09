#!/usr/bin/env bash
set -euo pipefail

VERSION="9.7.2"
BUILD="5951"
ARCHIVE="uniflash_sl.${VERSION}.${BUILD}.run"
URL="https://dr-download.ti.com/software-development/software-programming-tool/MD-QeJBJLj8gq/${VERSION}/${ARCHIVE}"
SHA256="0c5db4b7479083ac450b3f2b98fd0e9a72bcfc77c52dafb7d2e6c2d72b3a1d9e"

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
    echo "Usage: provision_flash.sh --cache-dir <directory>" >&2
    exit 1
fi
if [[ "$(uname -s)" != "Linux" || "$(uname -m)" != "x86_64" ]]; then
    echo "Automatic UniFlash provisioning currently supports Linux x86_64 only." >&2
    exit 1
fi
for tool in curl sha256sum flock; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Required provisioning tool not found: $tool" >&2
        exit 1
    fi
done

INSTALL_DIR="${CACHE_DIR}/uniflash_${VERSION}"
DOWNLOAD_DIR="${CACHE_DIR}/downloads"
mkdir -p "$CACHE_DIR" "$DOWNLOAD_DIR"
exec 9>"${CACHE_DIR}/.ti-6ph-provision.lock"
flock 9

if [[ ! -x "${INSTALL_DIR}/dslite.sh" ]]; then
    ARCHIVE_PATH="${DOWNLOAD_DIR}/${ARCHIVE}"
    if [[ ! -f "$ARCHIVE_PATH" ]] || ! printf '%s  %s\n' "$SHA256" "$ARCHIVE_PATH" | sha256sum -c - >/dev/null 2>&1; then
        echo "Downloading TI UniFlash ${VERSION} (about 372 MiB, first flash only) ..."
        curl -fL --retry 3 --progress-bar -o "${ARCHIVE_PATH}.tmp" "$URL"
        mv "${ARCHIVE_PATH}.tmp" "$ARCHIVE_PATH"
    fi
    printf '%s  %s\n' "$SHA256" "$ARCHIVE_PATH" | sha256sum -c -

    INSTALL_TMP="$(mktemp -d "${CACHE_DIR}/.uniflash.XXXXXX")"
    trap 'rm -rf "$INSTALL_TMP"' EXIT
    chmod +x "$ARCHIVE_PATH"
    "$ARCHIVE_PATH" --mode unattended --prefix "$INSTALL_TMP"
    INSTALL_ROOT="$INSTALL_TMP"
    if [[ ! -x "${INSTALL_ROOT}/dslite.sh" && -x "${INSTALL_TMP}/uniflash_${VERSION}/dslite.sh" ]]; then
        INSTALL_ROOT="${INSTALL_TMP}/uniflash_${VERSION}"
    fi
    if [[ ! -x "${INSTALL_ROOT}/dslite.sh" ]]; then
        echo "UniFlash installer completed without installing dslite.sh" >&2
        exit 1
    fi
    rm -rf "$INSTALL_DIR"
    mv "$INSTALL_ROOT" "$INSTALL_DIR"
    rm -rf "$INSTALL_TMP"
    trap - EXIT
fi

echo "UniFlash: ${INSTALL_DIR}"
