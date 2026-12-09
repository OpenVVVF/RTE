#!/usr/bin/env bash
set -euo pipefail

VERSION="25.11.1.LTS"
C2000WARE_VERSION="REL_C2000Ware_v26.02.00.00.LTS"
DOWNLOAD_ROOT="https://dr-download.ti.com/software-development/ide-configuration-compiler-or-debugger/MD-xqxJ05PLfM/${VERSION}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
TOOLS_DIR="${PROJECT_ROOT}/.tools"
INSTALL_DIR="${TOOLS_DIR}/ti-cgt-c2000_${VERSION}"
C2000WARE_DIR="${TOOLS_DIR}/c2000ware"

case "$(uname -s)-$(uname -m)" in
    Linux-x86_64)
        PACKAGE="ti_cgt_c2000_${VERSION}_linux-x64_installer.bin"
        SHA256="2f3a978e24a53279c9796ad374c32b530fc58fd085fd71288597846fe169c821"
        ;;
    Darwin-x86_64)
        PACKAGE="ti_cgt_c2000_${VERSION}_osx-x64_installer.app.zip"
        SHA256="8d14968dc1d3881f1bbd1712cfcdba2941a7097b5c33becbf8ab2ce77fe95a73"
        ;;
    Darwin-arm64)
        PACKAGE="ti_cgt_c2000_${VERSION}_osx-arm64_installer.app.zip"
        SHA256="d5d1fad7acc7cbacded63621fd5b9654cd4685f03c8be9f8f6b76f8b9458c21b"
        ;;
    *)
        echo "Unsupported host: $(uname -s) $(uname -m). TI publishes C2000 CGT for Linux x64, Windows x64, and macOS x64/arm64." >&2
        exit 2
        ;;
esac

mkdir -p "${TOOLS_DIR}"
if [ ! -x "${INSTALL_DIR}/bin/cl2000" ]; then
    ARCHIVE="${TOOLS_DIR}/${PACKAGE}"
    TMP_ARCHIVE="$(mktemp -p "${TOOLS_DIR}" "${PACKAGE}.XXXXXX")"
    trap 'rm -f "${TMP_ARCHIVE}"' EXIT
    echo "Downloading TI C2000 CGT ${VERSION} ..."
    curl -fL --retry 3 -o "${TMP_ARCHIVE}" "${DOWNLOAD_ROOT}/${PACKAGE}"
    if command -v sha256sum >/dev/null 2>&1; then
        ACTUAL_SHA256="$(sha256sum "${TMP_ARCHIVE}" | cut -d' ' -f1)"
    else
        ACTUAL_SHA256="$(shasum -a 256 "${TMP_ARCHIVE}" | cut -d' ' -f1)"
    fi
    if [ "${ACTUAL_SHA256}" != "${SHA256}" ]; then
        echo "SHA-256 mismatch: expected ${SHA256}, got ${ACTUAL_SHA256}" >&2
        exit 1
    fi
    mv "${TMP_ARCHIVE}" "${ARCHIVE}"
    chmod +x "${ARCHIVE}"

    if [[ "${PACKAGE}" == *.zip ]]; then
        UNPACK_DIR="$(mktemp -d -p "${TOOLS_DIR}" c2000-cgt-installer.XXXXXX)"
        trap 'rm -rf "${UNPACK_DIR}"; rm -f "${TMP_ARCHIVE}"' EXIT
        unzip -q "${ARCHIVE}" -d "${UNPACK_DIR}"
        INSTALLER=""
        for APP in "${UNPACK_DIR}"/*.app; do
            for CANDIDATE in "${APP}/Contents/MacOS/"*; do
                if [ -f "${CANDIDATE}" ]; then
                    INSTALLER="${CANDIDATE}"
                    break 2
                fi
            done
        done
        if [ -z "${INSTALLER}" ]; then
            echo "Could not locate the macOS installer executable." >&2
            exit 1
        fi
        chmod +x "${INSTALLER}"
        "${INSTALLER}" --mode unattended --prefix "${TOOLS_DIR}"
        rm -rf "${UNPACK_DIR}"
    else
        "${ARCHIVE}" --mode unattended --prefix "${TOOLS_DIR}"
    fi
fi

if [ ! -x "${INSTALL_DIR}/bin/cl2000" ]; then
    echo "Installation finished without ${INSTALL_DIR}/bin/cl2000" >&2
    exit 1
fi

if [ ! -d "${C2000WARE_DIR}/driverlib/f2837xd/driverlib" ]; then
    rm -rf "${C2000WARE_DIR}"
    git clone --filter=blob:none --depth 1 --sparse \
        --branch "${C2000WARE_VERSION}" \
        https://github.com/TexasInstruments/c2000ware-core-sdk.git "${C2000WARE_DIR}"
    git -C "${C2000WARE_DIR}" sparse-checkout set device_support/f2837xd driverlib/f2837xd
fi

cat <<EOF
TI C2000 tools are ready:
  Compiler:  ${INSTALL_DIR}
  C2000Ware: ${C2000WARE_DIR}

RTE auto-detects both from this checkout. For manual use:
  export C2000_CGT="${INSTALL_DIR}"
  export C2000WARE="${C2000WARE_DIR}"
EOF
