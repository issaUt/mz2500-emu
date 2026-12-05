#!/usr/bin/env sh
set -e
if [ -n "${MZ2500_HDD_WRITE+x}" ]; then
    echo "MZ2500_HDD_WRITE was removed. Use the HD menu Write protect setting." >&2
    exit 2
fi

fd1=
fd2=
boot_mode=
no_mz1r27=
host_root=
enable_midi=
while [ "$#" -gt 0 ]; do
    case "$1" in
        --fd1|--fd2)
            if [ "$#" -lt 2 ] || [ -z "$2" ] || [ "${2#--}" != "$2" ]; then
                printf 'Missing D88 path after %s.\n' "$1" >&2
                exit 2
            fi
            case "$2" in
                /*) image=$2 ;;
                *) image=$PWD/$2 ;;
            esac
            if [ "$1" = --fd1 ]; then fd1=$image; else fd2=$image; fi
            shift
            ;;
        --boot-mode)
            case "${2-}" in
                mz2500|mz2000|mz80b) boot_mode=$2 ;;
                *) echo '--boot-mode requires mz2500, mz2000, or mz80b.' >&2; exit 2 ;;
            esac
            shift
            ;;
        --no-mz1r27) no_mz1r27=1 ;;
        --midi) enable_midi=1 ;;
        --host-root)
            if [ "$#" -lt 2 ] || [ -z "$2" ] || [ "${2#--}" != "$2" ]; then
                printf 'Missing value after %s.\n' "$1" >&2
                exit 2
            fi
            host_root=$(cd "$2" && pwd)
            shift
            ;;
        -h|--help)
            echo 'Usage: run.sh [--fd1 IMAGE.D88] [--fd2 IMAGE.D88] [--boot-mode mz2500|mz2000|mz80b] [--no-mz1r27] [--host-root DIRECTORY] [--midi]'
            exit 0
            ;;
        *)
            printf 'Unknown option: %s\n' "$1" >&2
            exit 2
            ;;
    esac
    shift
done

cd "$(dirname "$0")"
roms=$PWD/roms
hdd=$MZ2500_HDD_IMAGE
d88=$fd1
if [ -z "$d88" ]; then d88=$MZ2500_D88_IMAGE; fi
if [ -n "$host_root" ]; then export MZ2500_HOST_ROOT="$host_root"; fi
if [ -n "$enable_midi" ]; then export MZ2500_ENABLE_MIDI=1; fi
    if [ -z "$MZ2500_FILE_HELPER" ] && [ -f "$PWD/build/windows/Release/mz2500_file_host.exe" ]; then
        export MZ2500_FILE_HELPER="$PWD/build/windows/Release/mz2500_file_host.exe"
    fi
    if [ -z "$MZ2500_MIDI_HELPER" ] && [ -f "$PWD/build/windows/Release/mz2500_midi_host.exe" ]; then
        export MZ2500_MIDI_HELPER="$PWD/build/windows/Release/mz2500_midi_host.exe"
    fi
if [ ! -x ./build/sdl/mz2500_sdl ]; then
    echo 'Build the WSL SDL version first (see docs/build.md).' >&2
    exit 1
fi
for path in "$roms/IPL.ROM" "$roms/KANJI.ROM" "$d88" "$fd2" "$hdd"; do
    if [ -n "$path" ] && [ ! -f "$path" ]; then
        printf 'File not found: %s\n' "$path" >&2
        exit 1
    fi
done
if [ -z "$SDL_VIDEODRIVER" ] && [ -n "$WAYLAND_DISPLAY" ]; then
    case "$WAYLAND_DISPLAY" in
        /*) wayland_socket=$WAYLAND_DISPLAY ;;
        *) wayland_socket=/mnt/wslg/runtime-dir/$WAYLAND_DISPLAY ;;
    esac
    if [ -S "$wayland_socket" ]; then export SDL_VIDEODRIVER=wayland; fi
fi
set -- "$roms/IPL.ROM" "$d88" "$roms/KANJI.ROM"
if [ -n "$hdd" ]; then
    if [ ! -f "$roms/SASI.ROM" ]; then
        echo 'HDD requires roms/SASI.ROM.' >&2
        exit 1
    fi
    mount=--hdd
    set -- "$@" "$mount" "$hdd" "$roms/SASI.ROM"
fi
if [ -n "$no_mz1r27" ]; then set -- "$@" --no-mz1r27; fi
if [ -n "$fd2" ]; then set -- "$@" --fd2 "$fd2"; fi
if [ -n "$boot_mode" ]; then set -- "$@" --boot-mode "$boot_mode"; fi
exec ./build/sdl/mz2500_sdl "$@"
