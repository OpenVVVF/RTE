#!/usr/bin/env bash
set -euo pipefail

IMAGE=""
DRY_RUN=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --image)
            IMAGE="$2"
            shift 2
            ;;
        --dry-run)
            DRY_RUN=1
            shift
            ;;
        *)
            echo "Usage: flash.sh --image <firmware.out> [--dry-run]" >&2
            exit 1
            ;;
    esac
done
if [[ ! -f "$IMAGE" ]]; then
    echo "Firmware image not found: $IMAGE" >&2
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../../.." && pwd)"
SDK_DIR="${PROJECT_ROOT}/.tools/c2000ware-core-sdk-699b8c6aa190cf7430a36bdcf7f5b1ea2e928063"
CCXML="${SDK_DIR}/device_support/f2837xd/common/targetConfigs/TMS320F28379D.ccxml"
if [[ ! -f "$CCXML" ]]; then
    echo "F28379D target configuration not found; run the RTE build to provision C2000Ware." >&2
    exit 1
fi

DSLITE=""
if command -v dslite.sh >/dev/null 2>&1; then
    DSLITE="$(command -v dslite.sh)"
elif command -v dslite >/dev/null 2>&1; then
    DSLITE="$(command -v dslite)"
else
    for root in "${UNIFLASH_ROOT:-}" "${PROJECT_ROOT}/.tools"/uniflash_* "${HOME}/ti"/uniflash_*; do
        for candidate in "${root}/dslite.sh" "${root}/dslite" "${root}/bin/dslite.sh"; do
            if [[ -n "$root" && -x "$candidate" ]]; then
                DSLITE="$candidate"
                break 2
            fi
        done
    done
fi
if [[ -z "$DSLITE" ]]; then
    bash "${SCRIPT_DIR}/provision_flash.sh" --cache-dir "${PROJECT_ROOT}/.tools"
    DSLITE="${PROJECT_ROOT}/.tools/uniflash_9.7.2/dslite.sh"
fi
if [[ ! -x "$DSLITE" ]]; then
    echo "TI UniFlash DSLite provisioning did not produce an executable." >&2
    echo "The verified firmware image is ready at: $IMAGE" >&2
    exit 1
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
    printf '%q ' "$DSLITE" --config="$CCXML" --flash --verify --run "$IMAGE"
    printf '\n'
else
    "$DSLITE" --config="$CCXML" --flash --verify --run "$IMAGE"
fi
