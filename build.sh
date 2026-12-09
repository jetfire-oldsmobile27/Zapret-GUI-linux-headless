#!/usr/bin/env bash
# Build helper for Zapret GUI (C++20 + Qt 6).
#
# Dependency auto-install is implemented only for Arch-based and Debian-based
# distributions. On other families the script still builds, but the required
# packages must be installed manually.
set -Eeuo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
BUILD_TYPE="Release"
INSTALL_PREFIX="/usr/local"
BUILD_GUI="ON"
BUILD_TESTS="ON"
INSTALL_DEPS="1"
RUN_RUNTIME_CHECK="1"
INSTALL_AFTER_BUILD="0"
JOBS="$(nproc 2>/dev/null || echo 2)"

ARCH_PACKAGES=(
    gcc make cmake ninja pkgconf
    qt6-base openssl
    curl nftables iproute2 polkit
    libnetfilter_queue libnfnetlink libmnl
)

DEBIAN_PACKAGES=(
    build-essential cmake ninja-build pkg-config
    qt6-base-dev qt6-base-dev-tools libssl-dev
    curl nftables iproute2
    libnetfilter-queue1 libnfnetlink0 libmnl0
)

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

info() {
    printf '[build] %s\n' "$*"
}

usage() {
    cat <<'EOF'
Zapret GUI — сборка и автоустановка зависимостей.

Использование:
  ./build.sh [параметры]

Параметры:
  --debug                 собрать Debug вместо Release
  --build-dir DIR         каталог сборки (по умолчанию ./build)
  --prefix DIR            префикс установки для --install (по умолчанию /usr/local)
  --install               выполнить cmake --install после сборки
  --headless-only         собрать без Qt Widgets (только CLI/headless)
  --no-tests              не собирать и не запускать тесты
  --no-deps               не устанавливать системные зависимости
  --skip-runtime-check    не проверять nfqws/библиотеки после сборки
  --jobs N                число параллельных задач (по умолчанию nproc)
  -h, --help              показать эту справку

Автоустановка пакетов работает только на Arch-based (Arch, Manjaro,
EndeavourOS, Garuda, Artix) и Debian-based (Debian, Ubuntu, Mint, Pop!_OS,
elementary, Zorin) дистрибутивах. На других системах установите зависимости
вручную; список пакетов выводится при ошибке.
EOF
}

while (($# > 0)); do
    case "$1" in
        --debug)
            BUILD_TYPE="Debug"
            ;;
        --build-dir)
            (($# >= 2)) || die "для --build-dir нужен каталог"
            BUILD_DIR="$2"
            shift
            ;;
        --prefix)
            (($# >= 2)) || die "для --prefix нужен путь"
            INSTALL_PREFIX="$2"
            shift
            ;;
        --install)
            INSTALL_AFTER_BUILD="1"
            ;;
        --headless-only)
            BUILD_GUI="OFF"
            ;;
        --no-tests)
            BUILD_TESTS="OFF"
            ;;
        --no-deps)
            INSTALL_DEPS="0"
            ;;
        --skip-runtime-check)
            RUN_RUNTIME_CHECK="0"
            ;;
        --jobs)
            (($# >= 2)) || die "для --jobs нужно число"
            JOBS="$2"
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            die "неизвестный параметр: $1 (см. ./build.sh --help)"
            ;;
    esac
    shift
done

[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || die "некорректное число --jobs: $JOBS"
if [[ "$BUILD_DIR" != /* ]]; then
    BUILD_DIR="${ROOT_DIR}/${BUILD_DIR}"
fi

detect_family() {
    case "${ZAPRET_GUI_DISTRO_FAMILY:-}" in
        arch|debian)
            printf '%s\n' "$ZAPRET_GUI_DISTRO_FAMILY"
            return
            ;;
    esac
    local ids=" "
    if [[ -r /etc/os-release ]]; then
        # shellcheck disable=SC1091
        . /etc/os-release
        ids=" ${ID:-} ${ID_LIKE:-} "
    fi
    case "$ids" in
        *" arch "*|*" archlinux "*|*" manjaro "*|*" endeavouros "*|*" garuda "*|*" artix "*)
            printf 'arch\n'
            ;;
        *" debian "*|*" ubuntu "*|*" linuxmint "*|*" pop "*|*" elementary "*|*" zorin "*)
            printf 'debian\n'
            ;;
        *)
            printf 'unknown\n'
            ;;
    esac
}

as_root() {
    if [[ "${EUID}" -eq 0 ]]; then
        "$@"
        return
    fi
    if command -v sudo >/dev/null 2>&1; then
        sudo "$@"
        return
    fi
    die "нужны права root (или sudo) для установки пакетов. Установите вручную: $*"
}

arch_has() {
    pacman -Q "$1" >/dev/null 2>&1
}

debian_has() {
    dpkg-query -W -f='${Status}' "$1" 2>/dev/null | grep -q 'install ok installed'
}

install_arch() {
    local missing=()
    local package
    for package in "${ARCH_PACKAGES[@]}"; do
        if ! arch_has "$package"; then
            missing+=("$package")
        fi
    done
    if ((${#missing[@]} == 0)); then
        info "все пакеты Arch уже установлены"
        return
    fi
    info "устанавливаю пакеты Arch: ${missing[*]}"
    as_root pacman -S --needed --noconfirm "${missing[@]}"
}

install_debian() {
    local missing=()
    local package
    for package in "${DEBIAN_PACKAGES[@]}"; do
        if ! debian_has "$package"; then
            missing+=("$package")
        fi
    done

    # The polkit package name changed between Debian/Ubuntu releases.
    if ! debian_has "policykit-1" && ! debian_has "pkexec"; then
        as_root apt-get update
        if apt-cache show policykit-1 >/dev/null 2>&1; then
            missing+=("policykit-1")
        elif apt-cache show pkexec >/dev/null 2>&1; then
            missing+=("pkexec")
        fi
    fi

    if ((${#missing[@]} == 0)); then
        info "все пакеты Debian/Ubuntu уже установлены"
        return
    fi
    info "устанавливаю пакеты Debian/Ubuntu: ${missing[*]}"
    as_root apt-get update
    as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y \
        --no-install-recommends "${missing[@]}"
}

install_dependencies() {
    if [[ "$INSTALL_DEPS" -eq 0 ]]; then
        info "автоустановка зависимостей отключена (--no-deps)"
        return
    fi
    local family
    family="$(detect_family)"
    case "$family" in
        arch)
            install_arch
            ;;
        debian)
            install_debian
            ;;
        *)
            printf 'warning: автоустановка зависимостей поддерживается только для Arch-based и Debian-based дистрибутивов.\n' >&2
            printf 'warning: установите Qt 6 (Core/Network/Gui/Widgets/Test), cmake, gcc, curl, nftables, iproute2 и libnetfilter_queue вручную.\n' >&2
            printf 'warning: на других семействах автосборка может потребовать ручной настройки путей и пакетов.\n' >&2
            ;;
    esac
}

install_dependencies

info "конфигурирую CMake (${BUILD_TYPE}, GUI=${BUILD_GUI}, tests=${BUILD_TESTS})"
cmake \
    -S "$ROOT_DIR" \
    -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DZAPRETGUI_BUILD_GUI="$BUILD_GUI" \
    -DZAPRETGUI_BUILD_TESTS="$BUILD_TESTS"

info "собираю (jobs=${JOBS})"
cmake --build "$BUILD_DIR" --parallel "$JOBS"

if [[ "$BUILD_TESTS" == "ON" && -x "${BUILD_DIR}/zapret-tests" ]]; then
    info "запускаю тесты"
    ctest --test-dir "$BUILD_DIR" --output-on-failure
fi

if [[ "$RUN_RUNTIME_CHECK" -eq 1 ]]; then
    info "проверяю runtime (nfqws, payload-файлы, shared libraries)"
    CHECK_STATE="${BUILD_DIR}/.runtime-check"
    if ! "${BUILD_DIR}/zapret-gui" \
        --app-dir "$ROOT_DIR" \
        --state-dir "$CHECK_STATE" \
        --check; then
        printf '\n' >&2
        printf 'error: runtime-проверка не пройдена.\n' >&2
        printf 'error: установите недостающие пакеты и повторите сборку.\n' >&2
        printf 'error: для Arch: sudo pacman -S libnetfilter_queue libnfnetlink libmnl\n' >&2
        printf 'error: для Debian/Ubuntu: sudo apt-get install libnetfilter-queue1 libnfnetlink0 libmnl0\n' >&2
        exit 1
    fi
fi

if [[ "$INSTALL_AFTER_BUILD" -eq 1 ]]; then
    info "устанавливаю в ${INSTALL_PREFIX}"
    as_root cmake --install "$BUILD_DIR" --prefix "$INSTALL_PREFIX"
fi

info "готово: ${BUILD_DIR}/zapret-gui"
