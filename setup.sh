#!/usr/bin/env bash
# Build the local Microsoft 365 runtime for x86-64 Linux.
#   ./setup.sh upstream  Fetch or validate the pinned installer
#   ./setup.sh fetch     Fetch upstream, runner, compiler, fonts and Direct2D
#   ./setup.sh all       Fetch dependencies and build shims and utilities
#   ./setup.sh wayland   Build the patched Wine libraries with Podman, including winefix
#   ./setup.sh winefix   Rebuild Wine components in a prepared build tree
#   ./setup.sh automation  Rebuild VBScript and OLE for Outlook automation
#   ./setup.sh office-api  Rebuild oleacc, shell32, winspool and wldap32: contacts, no repair at every start, printers, no abort
#   ./setup.sh onenote  Rebuild only the OneNote Direct2D library
#   ./setup.sh text      Build the OneNote word segmenter and its integration test
#   ./setup.sh toast     Build the bridge from Outlook's notifications to the desktop and its test
#   ./setup.sh drag        Build the ole32.dll that lets files be dragged to Linux programs
#   ./setup.sh powerpoint  Build the Presenter View compatibility DLL
#   ./setup.sh powerpoint-video  Rebuild the Wine libraries for embedded video
#   ./setup.sh display   Rebuild win32u and the X11 driver for Outlook's window drawing
#   ./setup.sh redraw    Rebuild the Outlook repaint helper
#   ./setup.sh test-redraw  Check synthetic Outlook controls inside the Wine prefix
#   ./setup.sh chat      Build, test and register Teams chat links in the Office prefix
#   ./setup.sh teams     Install Microsoft's Teams Meeting Add-in for Outlook
#   ./setup.sh undo-teams  Remove the add-in again. .NET Framework stays
#   ./setup.sh test-shaders   Check Direct2D shader reuse and time device creation
#   ./setup.sh test-http   Test WinHTTP locally with synthetic responses
#   ./setup.sh test-video   Test video pause, resume and packet order in a temporary prefix
#   ./setup.sh outlook-home  Start Outlook attachment saves in the Linux home directory
#   ./setup.sh pdf         Open Outlook PDF attachments in native Edge
#   ./setup.sh undo-pdf    Restore Wine browser defaults for this integration
#   ./setup.sh desktop   Install desktop entries and ~/.local/bin/ms365
#   ./setup.sh associations   Install desktop entries and select Office for supported files
set -euo pipefail
R=$(cd "$(dirname "$0")" && pwd)
source "$R/versions.env"
extra_sources=()
if [[ -f "$R/local/build.sh" ]]; then source "$R/local/build.sh"; fi
upstream() (
  set -e
  if [[ ! -e "$R/upstream" ]]; then
    tmp=$(mktemp -d "$R/.upstream.XXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    git init -q "$tmp"
    git -C "$tmp" remote add origin https://github.com/Tombert/office365_flake.git
    git -C "$tmp" fetch --no-tags --depth=1 origin "$UPSTREAM_REV"
    git -C "$tmp" checkout -q --detach "$UPSTREAM_REV"
    mv -T "$tmp" "$R/upstream"
    trap - EXIT
  fi
  [[ -d "$R/upstream/.git" && $(git -C "$R/upstream" rev-parse HEAD) == "$UPSTREAM_REV" ]] &&
    [[ -z $(git -C "$R/upstream" status --porcelain) ]] || {
    echo "Unexpected upstream version or uncommitted changes. Review upstream/ before rebuilding." >&2
    exit 1
  }
)

DL=$R/dl; mkdir -p "$DL" "$R/runner" "$R/shims"
get() { [ -s "$DL/$2" ] || { echo "== $2"; curl -fL --retry 3 -o "$DL/$2.part" "$1" && mv "$DL/$2.part" "$DL/$2"; }; }

fetch() {
  upstream
  local gh=https://github.com
  get $gh/GloriousEggroll/proton-ge-custom/releases/download/$GE/$GE-x86_64.tar.gz $GE.tar.gz
  get $gh/Open-Wine-Components/umu-launcher/releases/download/$UMU/umu-launcher-$UMU-zipapp.tar umu.tar
  get https://ziglang.org/download/$ZIG/zig-x86_64-linux-$ZIG.tar.xz zig.tar.xz
  get $gh/microsoft/Selawik/releases/download/1.01/Selawik_Release.zip selawik.zip
  (cd "$DL" && sha256sum -c "$R/downloads.sha256")
  [ -d "$R/runner/$GE" ] || { tar -xzf "$DL/$GE.tar.gz" -C "$R/runner"; mv "$R/runner/$GE-x86_64" "$R/runner/$GE" 2>/dev/null || true; }
  [ -x "$R/runner/umu/umu-run" ] || tar -xf "$DL/umu.tar" -C "$R/runner"
  [ -x "$R/runner/zig/zig" ] || { mkdir -p "$R/runner/zig"; tar -xJf "$DL/zig.tar.xz" -C "$R/runner/zig" --strip-components=1; }
  [ -f "$R/shims/fonts/selawk.ttf" ] || { mkdir -p "$R/shims/fonts"; unzip -ojq "$DL/selawik.zip" '*.ttf' -d "$R/shims/fonts"; }
  # Use a recent Direct2D library for ribbon rendering. See upstream/d2d1-fix.
  [ -s "$DL/d2d1.dll" ] || podman run --rm --security-opt label=disable -v "$DL:/out" registry.fedoraproject.org/fedora:45 sh -ec '
    dnf -yq install cpio >/dev/null; cd /tmp; dnf -yq download wine-core.x86_64 >/dev/null
    rpm2cpio wine-core-*.rpm | cpio -idmu --quiet "*x86_64-windows/d2d1.dll"
    cp "$(find . -name d2d1.dll | head -1)" /out/d2d1.dll; rpm -qp --qf "%{VERSION}-%{RELEASE}\n" wine-core-*.rpm > /out/wine-dlls.version'
}

test_shaders() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local exe="$R/tools/outlook-shaders-test.exe" enabled expected
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -o "$exe" \
    "$R/tests/outlook-shaders.c" -ld3d11 -ldxguid
  MS365_OUTLOOK_SHADER_CACHE=1 WINEDEBUG=-all "$R/ms365" exec "$exe" blobs 2>&1 |
    grep '^test: independent blobs'
  for enabled in 0 1; do
    expected=$((72 * enabled))
    MS365_OUTLOOK_SHADER_CACHE=$enabled WINEDEBUG=-all,+d3dcompiler "$R/ms365" exec "$exe" 2>&1 |
      awk -v expected="$expected" '
        /Reused Direct2D shader/ {hits++}
        /^test: Direct2D/ {print; done=1}
        END {print "Shader cache hits:", hits+0; if (!done || hits+0 != expected) exit 1}'
  done
)

test_http() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -o "$R/tools/outlook-http-test.exe" \
    "$R/tests/outlook-http.c" -lwinhttp
  python3 "$R/tests/test_outlook_http.py"
)

# Generates a short H.264 clip with ffmpeg and plays it in a temporary Wine prefix.
# The Office prefix is not used.
test_video() (
  local lib=$R/runner/$GE/files/lib wine=$R/runner/$GE/files/bin/wine d encoder found=
  [[ -x $wine && -x $R/runner/zig/zig ]] || { echo 'Run ./setup.sh fetch first' >&2; exit 1; }
  command -v ffmpeg >/dev/null || { echo 'test-video needs ffmpeg to generate its test clip' >&2; exit 1; }
  mkdir -p "$R/shims/build"
  d=$(mktemp -d "$R/shims/build/video.XXXXXX")
  export WINEPREFIX=$d/prefix WINEDEBUG=-all WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree=d;mshtml=d'
  trap '"${wine}server" -k 2>/dev/null || true; rm -rf -- "$d"' EXIT
  # No B-frames, so the time stamps rise from packet to packet.
  for encoder in libx264 libopenh264; do
    ffmpeg -v error -nostdin -y -f lavfi -i testsrc=size=320x240:rate=30 -t 20 -an \
      -c:v "$encoder" -bf 0 -pix_fmt yuv420p "$d/test.mp4" 2>"$d/ffmpeg.log" && { found=1; break; }
  done
  [[ -n $found ]] || { echo 'test-video needs ffmpeg with the libx264 or libopenh264 encoder' >&2; exit 1; }
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -municode -o "$d/video-test.exe" \
    "$R/tests/powerpoint-video.c" -lmf -lmfplat -lmfuuid -lole32 -luuid
  # Wine's demuxer loads the runner's own FFmpeg libraries.
  export LD_LIBRARY_PATH="$lib/x86_64-linux-gnu:$lib/i386-linux-gnu"
  unset DISPLAY WAYLAND_DISPLAY
  mkdir "$WINEPREFIX"
  "$wine" wineboot -u >/dev/null 2>&1 || { echo 'Could not create the temporary Wine prefix' >&2; exit 1; }
  timeout 120 "$wine" "$d/video-test.exe" "Z:$d/test.mp4" 2>/dev/null
)

outlook_home() (
  local x="$R/data/prefix/dosdevices/x:"
  [[ -d "$x" && "$x" -ef "$HOME" ]] || { echo 'X: must point at your Linux home' >&2; exit 1; }
  "$R/ms365" exec reg add 'HKCU\Software\Microsoft\Office\16.0\Outlook\Options' \
    /v DefaultPath /t REG_SZ /d 'X:\' /f
)

# Outlook marshals the shell's activation callbacks before invoking the PDF
# command. Generate a real COM proxy/stub pair using the existing Wine SDK.
attachment_proxy() (
  local prefix="$R/data/prefix" name=ms365-handler.dll
  local dll="$prefix/drive_c/windows/system32/$name" win="C:\windows\system32\\$name"
  local host='{35094A87-8BB1-4237-96C6-C417EEBDB078}' info='{997706EF-F880-453B-8118-39E1A2D2655A}'
  local clsid="HKCR\CLSID\\$host\InprocServer32" id current found=0
  for id in "$host" "$info"; do
    current=$("$R/ms365" exec reg query "HKCR\Interface\\$id\ProxyStubClsid32" /ve 2>/dev/null |
      tr -d '\r' | sed -n 's/^.*REG_SZ  *//p') || current=
    [[ -z "$current" || ${current^^} == "$host" ]] ||
      { echo "Preserving existing COM proxy for $id" >&2; exit 1; }
    if [[ -n "$current" ]]; then ((++found)); fi
  done
  current=$("$R/ms365" exec reg query "$clsid" /ve 2>/dev/null |
    tr -d '\r' | sed -n 's/^.*REG_SZ  *//p') || current=
  [[ -z "$current" || ${current,,} == "${win,,}" ]] ||
    { echo "Preserving the existing activation host" >&2; exit 1; }
  if [[ $1 == undo-pdf ]]; then
    if [[ $found == 2 && -n "$current" && -f "$dll" ]]; then
      "$R/ms365" exec regsvr32.exe /s /u "$win"
      unlink "$dll"
    fi
    exit 0
  fi
  local inc="$R/shims/build/wayland/work/proton-ge-custom/wine/include" img d
  [[ -f "$inc/shobjidl.idl" ]] || { echo 'Run ./setup.sh wayland first' >&2; exit 1; }
  d=$(mktemp -d "$R/shims/build/handler.XXXXXX")
  trap 'rm -rf -- "$d"' EXIT
  cp "$R/tools/outlook-handler.idl" "$d/handler.idl"
  img=$(sed -n 's/^IMG=\([^ ]*\).*/\1/p' "$R/upstream/wayland-fix/build.sh")
  podman run --rm --userns=keep-id --security-opt label=disable --network=none \
    -v "$inc:/idl:ro" -v "$d:/work" -w /work -e CCACHE_DISABLE=1 "$img" bash -ec '
      x86_64-w64-mingw32-widl -I/idl -m64 -Oif -h -u -p handler.idl
      x86_64-w64-mingw32-widl --dlldata-only handler
      printf "EXPORTS\n DllGetClassObject PRIVATE\n DllCanUnloadNow PRIVATE\n DllRegisterServer PRIVATE\n DllUnregisterServer PRIVATE\n" > handler.def
      x86_64-w64-mingw32-gcc -O2 -shared -DREGISTER_PROXY_DLL -Wl,--no-insert-timestamp \
        -o ms365-handler.dll handler.def handler_i.c handler_p.c dlldata.c -lrpcrt4 -lole32 -luuid'
  if ! cmp -s "$d/$name" "$dll"; then
    mv -f "$d/$name" "$dll"
  fi
  "$R/ms365" exec regsvr32.exe /s "$win"
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -o "$d/handler-test.exe" \
    "$R/tests/outlook-handler.c" -lole32 -luuid
  "$R/ms365" exec "$d/handler-test.exe"
)

pdf() (
  R=$(realpath "$R")
  local key='HKCU\Software\Wine\WineBrowser' marker="$R/data/prefix/.ms365-pdf"
  local cmd="$R/tools/outlook-pdf.py,xdg-open" old
  [[ -f "$R/data/prefix/user.reg" && -x "$R/tools/outlook-pdf.py" ]] || exit 1
  if [[ $1 == pdf && ! -x /usr/bin/microsoft-edge-stable ]]; then
    echo "Install native Microsoft Edge Stable before enabling the Outlook PDF helper" >&2
    exit 1
  fi
  [[ "$R" != *[,[:space:]]* && ${#R} -lt 80 ]] || { echo "Use a short checkout path without commas or spaces" >&2; exit 1; }
  old=$("$R/ms365" exec reg query "$key" /v Browsers 2>/dev/null | tr -d '\r' | sed -n 's/^ *Browsers  *REG_[^ ]*  *//p') || old=
  # Accept an entry of this helper with an earlier path. The Office container may no longer contain that path.
  if [[ -n "$old" && $old != */tools/outlook-pdf.py,xdg-open ]]; then
    echo "Preserving the existing Wine browser setting" >&2
    exit 1
  fi
  attachment_proxy "$1"
  if [[ $1 == undo-pdf ]]; then
    [[ -z "$old" ]] || "$R/ms365" exec reg delete "$key" /v Browsers /f
    unlink "$marker" 2>/dev/null || true
  else
    # Without /f reg.exe asks before overwriting an existing value. No stdin means no overwrite.
    [[ $old == "$cmd" ]] || "$R/ms365" exec reg add "$key" /v Browsers /t REG_SZ /d "$cmd" ${old:+/f} </dev/null
    touch "$marker"
  fi
)

chat() (
  local system32="$R/data/prefix/pfx/drive_c/windows/system32"
  [[ -d "$system32" ]] || { echo "Install Office first" >&2; exit 1; }
  [[ $(xdg-mime query default x-scheme-handler/msteams) == *.desktop ]] ||
    { echo "Install a Linux Teams app that opens msteams links first" >&2; exit 1; }
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local compiler=("$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall)
  local libs=(-lshell32 -ladvapi32 -luser32 -lgdi32 -loleacc -loleaut32 -lole32 -luuid)
  "${compiler[@]}" -o "$R/tools/outlook-chat-test.exe" "$R/tests/outlook-chat.c" "${libs[@]}"
  "$R/ms365" exec "$R/tools/outlook-chat-test.exe"
  "${compiler[@]}" -Wl,--subsystem,windows -o "$R/tools/ms365-chat.exe" "$R/tools/outlook-chat.c" "${libs[@]}"
  local tmp
  tmp=$(mktemp "$system32/ms365-chat.XXXXXX")
  trap 'rm -f -- "$tmp"' EXIT
  install -m755 "$R/tools/ms365-chat.exe" "$tmp"
  mv -f "$tmp" "$system32/ms365-chat.exe"
  "$R/ms365" exec "$system32/ms365-chat.exe" --register
  touch "$R/data/prefix/.ms365-chat"
)

teams() (
  local pfx="$R/data/prefix/pfx" net48=ndp48-x86-x64-allos-enu.exe net40=dotNetFx40_Full_x86_x64.exe
  local system32="$pfx/drive_c/windows/system32" syswow64="$pfx/drive_c/windows/syswow64"
  local local="$pfx/drive_c/users/steamuser/AppData/Local" pid folder
  local settings="$local/Publishers/8wekyb3d8bbwe/TeamsSharedConfig"
  local key='HKLM\Software\Classes\TeamsAddin.FastConnect\CLSID'
  [[ -d "$system32" ]] || { echo "Install Office first" >&2; exit 1; }
  for pid in $(pgrep -ix '(outlook|winword|excel|powerpnt|onenote)\.exe'); do
    ! grep -zFqx -e "WINEPREFIX=${pfx%/pfx}" -e "WINEPREFIX=$pfx" -e "WINEPREFIX=$pfx/" "/proc/$pid/environ" 2>/dev/null ||
      { echo "Close all Office apps first" >&2; exit 1; }
  done
  # Earlier versions had a button of their own.
  if [[ -f "$system32/ms365teams.dll" ]]; then
    "$R/ms365" exec regsvr32 /s /u ms365teams.dll
    rm -f -- "$system32/ms365teams.dll"
  fi
  if [[ $1 == undo-teams ]]; then
    [[ ! -s "$DL/teams-addin.msi" ]] || "$R/ms365" exec msiexec /x "Z:$DL/teams-addin.msi" /qn
    "$R/ms365" exec reg delete "$key" /f || true
    rm -f -- "$settings/tma_settings.json" "$settings/app_switcher_settings.json"
    # The package removes its registration, but not its files.
    rm -rf -- "${local:?}/Microsoft/TeamsMeetingAdd-in"
    exit
  fi
  python3 "$R/tools/outlook-teams.py" "$local" "${@:2}"
  command -v 7z >/dev/null || { echo "Install 7z first (7zip or p7zip)" >&2; exit 1; }
  # The launcher copies the library at the next start of an app. The installers below need it now.
  ole32_shim
  cp --remove-destination --no-preserve=mode "$R/shims/ole32.dll" "$system32/ole32.dll"
  tmp=$(mktemp -d "$DL/teams.XXXXXX")
  trap 'rm -rf -- "$tmp"' EXIT

  # The add-in needs Microsoft's .NET Framework. Wine Mono can't host it.
  get "https://download.visualstudio.microsoft.com/download/pr/7afca223-55d2-470a-8edc-6a1739ae3252/abd170b4b0ec15ad0222a809b761a036/$net48" $net48
  get "https://download.microsoft.com/download/9/5/A/95A9616B-7A37-4AF6-BC36-D6EA96C8DAAE/$net40" $net40
  (cd "$DL" && sha256sum -c "$R/dotnet.sha256")
  # The complete installer starts with .NET 4.0, which deletes a file of the runner through a link,
  # and fails. Install the 4.8 package directly. It fails if it can't write to mscoree.dll, which is
  # a link to a read-only file of the runner, so put a copy there.
  if [[ ! -f "$pfx/drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll" ]]; then
    for folder in "$system32" "$syswow64"; do
      cp --remove-destination --no-preserve=mode "$(readlink -f "$folder/mscoree.dll")" "$folder/mscoree.dll"
    done
    7z x -y -bso0 -bsp0 -o"$tmp" "$DL/$net48" -x'!NetFx4*'
    WINEDLLOVERRIDES="fusion=b;winemenubuilder.exe=d" "$R/ms365" exec msiexec /i "Z:$tmp/netfx_Full_x64.msi" /qn EXTUI=1
  fi
  # Then replace it with Microsoft's loader. Only .NET 4.0 contains that file. This also repairs the
  # prefix after a runner update, which restores the link.
  7z x -y -bso0 -bsp0 -o"$tmp" "$DL/$net40" netfx_Core.mzz
  7z x -y -bso0 -bsp0 -o"$tmp" "$tmp/netfx_Core.mzz" _003_mscoree_dll_{amd64,x86} _017_mscorees_dll_{amd64,x86}
  cp --remove-destination --no-preserve=mode "$tmp/_003_mscoree_dll_amd64" "$system32/mscoree.dll"
  cp --remove-destination --no-preserve=mode "$tmp/_003_mscoree_dll_x86" "$syswow64/mscoree.dll"
  cp --remove-destination --no-preserve=mode "$tmp/_017_mscorees_dll_amd64" "$system32/mscorees.dll"
  cp --remove-destination --no-preserve=mode "$tmp/_017_mscorees_dll_x86" "$syswow64/mscorees.dll"
  local net='Microsoft\.NETFramework' software
  for software in 'HKLM\Software' 'HKLM\Software\Wow6432Node'; do
    folder='C:\windows\Microsoft.NET\Framework64\'
    [[ $software != *Wow6432Node ]] || folder='C:\windows\Microsoft.NET\Framework\'
    "$R/ms365" exec reg add "$software\\$net" /v InstallRoot /d "$folder" /f
    "$R/ms365" exec reg add "$software\\$net\\Policy\\v4.0" /v 30319 /d 30319-30319 /f
  done
  "$R/ms365" exec reg add 'HKCU\Software\Wine\DllOverrides' /v mscoree /d native /f

  # Microsoft ships the add-in inside the Teams package. Teams itself is not installed.
  if [[ ! -s "$DL/teams-addin.msi" ]]; then
    curl -fL --retry 3 -o "$tmp/teams.msix" 'https://go.microsoft.com/fwlink/?linkid=2196106'
    unzip -ojq "$tmp/teams.msix" MicrosoftTeamsMeetingAddinInstaller.msi -d "$tmp"
    mv "$tmp/MicrosoftTeamsMeetingAddinInstaller.msi" "$DL/teams-addin.msi"
  fi
  "$R/ms365" exec msiexec /i "Z:$DL/teams-addin.msi" /qn
  # The package relies on CurVer, which Wine's CLSIDFromProgID does not follow.
  "$R/ms365" exec reg add "$key" /ve /d '{19A6E644-14E6-4A60-B8D7-DD20610A871D}' /f
  compgen -G "$local/Microsoft/TeamsMeetingAdd-in/*/x64/Microsoft.Teams.AddinLoader.dll" >/dev/null ||
    { echo "The add-in was not installed" >&2; exit 1; }
  echo "Start Outlook to see Microsoft's Teams meeting button."
)

redraw() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local compiler=("$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall)
  if [[ ${1:-} == test ]]; then
    "${compiler[@]}" -o "$R/tools/outlook-redraw-test.exe" "$R/tests/outlook-redraw.c" -luser32 -lgdi32
    "$R/ms365" exec "$R/tools/outlook-redraw-test.exe"
    exit
  fi
  "${compiler[@]}" -o "$R/tools/outlook-redraw.new.exe" "$R/tools/outlook-redraw.c" -luser32 -lgdi32
  mv -f "$R/tools/outlook-redraw.new.exe" "$R/tools/outlook-redraw.exe"
)

powerpoint() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local dir="$R/shims/powerpoint"
  mkdir -p "$dir"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -s -shared \
    -o "$dir/mfsensorgroup.new.dll" "$R/tools/powerpoint-sensor.c"
  mv -f "$dir/mfsensorgroup.new.dll" "$dir/mfsensorgroup.dll"
)

build_text() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local flags=(-target x86_64-windows-gnu -O2 -Wall -std=c++17 -fno-exceptions -fno-rtti -nostdlib++ -s)
  local libs=(-lole32 -luuid -lapi-ms-win-core-winrt-string-l1-1-0)
  "$R/runner/zig/zig" cc "${flags[@]}" -shared -o "$R/shims/ms365text.new.dll" \
    "$R/tools/word-segmenter.cpp" "${libs[@]}"
  "$R/runner/zig/zig" cc "${flags[@]}" -o "$R/tools/word-segmenter-test.exe" \
    "$R/tests/word-segmenter.cpp" "${libs[@]}" -lapi-ms-win-core-winrt-l1-1-0
  mv -f "$R/shims/ms365text.new.dll" "$R/shims/ms365text.dll"
)

build_toast() (
  export ZIG_GLOBAL_CACHE_DIR="$R/shims/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$R/shims/build/zig-local"
  local flags=(-target x86_64-windows-gnu -O2 -Wall -s) cpp=(-std=c++17 -fno-exceptions -fno-rtti -nostdlib++)
  local libs=(-lole32 -loleaut32 -luuid -ladvapi32 -lrpcrt4 -lapi-ms-win-core-winrt-string-l1-1-0) d
  mkdir -p "$R/shims/build"
  d=$(mktemp -d "$R/shims/build/toast.XXXXXX")
  trap 'rm -rf -- "$d"' EXIT
  "$R/runner/zig/zig" cc "${flags[@]}" -c -o "$d/proxy.o" "$R/tools/toast-proxy.c"
  "$R/runner/zig/zig" cc "${flags[@]}" "${cpp[@]}" -shared -o "$d/ms365toast.dll" \
    "$R/tools/outlook-toast.cpp" "$d/proxy.o" "${libs[@]}"
  "$R/runner/zig/zig" cc "${flags[@]}" "${cpp[@]}" -municode -o "$R/tools/outlook-toast-test.exe" \
    "$R/tests/outlook-toast.cpp" "$d/proxy.o" "${libs[@]}" -lapi-ms-win-core-winrt-l1-1-0
  mv -f "$d/ms365toast.dll" "$R/shims/ms365toast.dll"
)

# Office loads this in place of ole32.dll. The launcher copies it into the prefix.
ole32_shim() (
  upstream
  local U=$R/upstream b=$R/shims/build
  export ZIG_GLOBAL_CACHE_DIR="$b/zig-cache" ZIG_LOCAL_CACHE_DIR="$b/zig-local"
  mkdir -p "$b"; cd "$b"
  # An interrupted setup can leave a venv without pefile. Rebuild it then.
  "$b/venv/bin/python" -Ic 'import pefile' 2>/dev/null || { python3 -m venv --clear "$b/venv"; "$b/venv/bin/pip" -q install pefile==2024.8.26; }
  "$b/venv/bin/python" -I "$U/ole32-shim/gen-def.py" "$R/runner/$GE/files/lib/wine/x86_64-windows/ole32.dll" "$b/ole32.def"
  sed -i 's/^  DoDragDrop = .*/  DoDragDrop/' "$b/ole32.def"   # In tools/office-drag.c
  # Fix the passive second instance, then support Microsoft's Teams add-in.
  cp -f "$U/ole32-shim/shim.c" "$b/shim.c"
  patch -s "$b/shim.c" < "$R/patches/shim-passive-instance.diff"
  patch -s "$b/shim.c" < "$R/patches/shim-teams-addin.diff"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -shared -O2 -Wall -o "$R/shims/ole32.dll" "$b/shim.c" "$R/tools/office-drag.c" "$b/ole32.def" "${extra_sources[@]}"
  "$R/runner/zig/zig" cc -target x86_64-windows-gnu -O2 -Wall -s -o "$R/tools/office-drag-test.exe" "$R/tests/office-drag.c" -lole32 -luuid
)

shims() {
  upstream
  local zig=$R/runner/zig/zig U=$R/upstream b=$R/shims/build
  export ZIG_GLOBAL_CACHE_DIR=$b/zig-cache ZIG_LOCAL_CACHE_DIR=$b/zig-local
  mkdir -p "$b"; cd "$b"
  "$zig" cc -target x86_64-windows-gnu -shared -O2 -Wall -o "$R/shims/sppc.dll" "$U/sppc/sppc.c"
  ole32_shim
  "$zig" cc -target x86_64-windows-gnu -shared -O2 -Wall -o "$R/shims/ms365uia.dll" "$U/uia-shim/uia.c" -lole32 -luuid
  # Override the Wine signature at offset 64 so Proton loads the library as native.
  for f in d2d1.dll; do
    cp -f "$DL/$f" "$R/shims/$f"
    [ "$(dd if="$R/shims/$f" bs=1 skip=64 count=16 2>/dev/null)" = "Wine builtin DLL" ] || { echo "$f: missing Wine signature" >&2; exit 1; }
    printf 'ms365 native DLL' | dd of="$R/shims/$f" bs=1 seek=64 count=16 conv=notrunc 2>/dev/null
  done
  "$zig" cc -target x86_64-windows-gnu -O2 -Wall -o "$R/tools/wintool.exe" "$R/tools/wintool.c" -lgdi32
  redraw
  powerpoint
  build_text
  build_toast
  rm -f "$R"/tools/*.pdb "$R"/shims/*.pdb "$R"/shims/*.lib; ls -la "$R"/shims/*.dll
}

wayland() {
  upstream
  grep -qxF "TAG=$GE" "$R/upstream/wayland-fix/build.sh" || { echo "Runner version does not match the Wine build" >&2; exit 1; }
  local w=$R/shims/build/wayland so=$R/runner/$GE/files/lib/wine/x86_64-unix/winewayland.so
  mkdir -p "$w/bin" "$w/src"; cp -f "$R"/upstream/wayland-fix/{build.sh,*.patch} "$w/src/"
  [ -z "$(ls "$R"/patches/*.patch 2>/dev/null)" ] || cp -f "$R"/patches/*.patch "$w/src/"
  # Apply local patches after the three upstream changes.
  for p in "$R"/patches/*.patch; do [ ! -f "$p" ] || sed -i "/touch-as-mouse.patch\"$/a patch -p1 < \"\$here/$(basename "$p")\"" "$w/src/build.sh"; done
  printf '#!/bin/sh\n[ "$1" = run ] && { shift; exec podman run --userns=keep-id --security-opt label=disable "$@"; }\nexec podman "$@"\n' > "$w/bin/docker"; chmod +x "$w/bin/docker"
  PATH="$w/bin:$PATH" bash "$w/src/build.sh" "$w/work"
  [ -f "$so.orig" ] || cp -p "$so" "$so.orig"
  install -m755 "$w/src/winewayland.so" "$so"; sha256sum "$so" "$so.orig"
  winefix
  automation
  office_api
  powerpoint_video
  onenote
}

apply_wine_patch() {  # Skip patches already applied by an earlier step.
  local tree=$R/shims/build/wayland/work/proton-ge-custom/wine
  patch -d "$tree" -p1 -R -s -f --dry-run < "$1" >/dev/null 2>&1 || patch -d "$tree" -p1 < "$1"
}

winefix() {  # Reuse the build tree and SDK from the wayland step.
  local B=$R/shims/build/wayland/work lib=$R/runner/$GE/files/lib/wine p f
  local img; img=$(sed -n 's/^IMG=\([^ ]*\).*/\1/p' "$R/upstream/wayland-fix/build.sh")
  for p in "$R"/patches/*.patch; do apply_wine_patch "$p"; done
  # Wine windows.web with IVector<IJsonValue> support for JsonArray.
  cp -f "$R"/patches/windows.web/* "$B/proton-ge-custom/wine/dlls/windows.web/"
  podman run --rm --userns=keep-id --security-opt label=disable -v "$B:$B" -w "$B/obj-wine64" -e HOME="$B" -e CCACHE_DISABLE=1 \
    "$img" bash -euc "{ make depend && make -j\$(nproc) dlls/winex11.drv/winex11.so dlls/win32u/win32u.so dlls/winhttp/x86_64-windows/winhttp.dll dlls/d3dcompiler_47/x86_64-windows/d3dcompiler_47.dll dlls/windows.web/x86_64-windows/windows.web.dll dlls/combase/x86_64-windows/combase.dll; } > build-fix.log 2>&1 || { tail -40 build-fix.log; exit 1; }
      strip -o $B/winex11.so dlls/winex11.drv/winex11.so; strip -o $B/win32u.so dlls/win32u/win32u.so
      for d in winhttp d3dcompiler_47 windows.web combase; do x86_64-w64-mingw32-strip -o $B/\$d.dll dlls/\$d/x86_64-windows/\$d.dll 2>/dev/null || cp dlls/\$d/x86_64-windows/\$d.dll $B/\$d.dll; done"
  for f in x86_64-unix/winex11.so x86_64-unix/win32u.so x86_64-windows/winhttp.dll x86_64-windows/d3dcompiler_47.dll x86_64-windows/windows.web.dll x86_64-windows/combase.dll; do
    [ -f "$lib/$f.orig" ] || cp -p "$lib/$f" "$lib/$f.orig"
    install -m755 "$B/${f##*/}" "$lib/$f"; sha256sum "$lib/$f" "$lib/$f.orig"
  done
}

automation() {
  build_wine_dll vbscript global.c vbscript-active-object
  build_wine_dll ole32 storage32.c ole32-storage
}

# Calls that Wine left out or answers only once: Outlook closes a contact window without the
# first, Office repairs itself at every start without the second, late printers need the third.
# Without the last one Outlook sometimes ends itself at the start.
office_api() {
  build_wine_dll oleacc propservice.c oleacc-window-annotations
  build_wine_dll shell32 assoc.c shell32-default-app-query
  build_wine_dll winspool.drv info.c winspool-late-printers
  build_wine_dll wldap32 init.c wldap32-init-error
}

powerpoint_video() {
  build_wine_dll mf session.c mf-powerpoint-video evr.c mf-renderer-deadlock
  build_wine_dll mfmp4srcsnk mfsrcsnk/media_source.c mf-source-resume
  build_wine_dll evr presenter.c evr-powerpoint-video
  build_display
  # The launcher keeps slide shows accelerated only with all these fixes in place.
  touch "$R/runner/$GE/.ms365-ppt-accelerated"
}

# Print the build directory with the same spelling as in the generated Makefile.
# Several paths can lead to one checkout, such as /var/home and /home on Fedora.
wine_build_dir() {
  local B=$R/shims/build/wayland/work tree
  [[ -f $B/obj-wine64/Makefile ]] || { echo 'Run ./setup.sh wayland first' >&2; return 1; }
  tree=$(sed -n 's/^srcdir = //p' "$B/obj-wine64/Makefile" | head -1)
  [[ $tree -ef $B/proton-ge-custom/wine ]] || { echo "Unexpected Wine source directory" >&2; return 1; }
  echo "${tree%/proton-ge-custom/wine}"
}

# Rebuild win32u and the X11 driver together. Both decide where a window's contents go.
build_display() (
  set -e
  local B lib=$R/runner/$GE/files/lib/wine/x86_64-unix img tmp='' f
  B=$(wine_build_dir)
  for f in win32u winex11; do [[ -f $lib/$f.so.orig ]] || { echo 'Run ./setup.sh wayland first' >&2; exit 1; }; done
  for f in win32u-clip-before-shape win32u-keyed-mutex-timeout win32u-offscreen-present-wait wine-maximized-region winex11-office-class; do apply_wine_patch "$R/patches/$f.patch"; done
  img=$(sed -n 's/^IMG=\([^ ]*\).*/\1/p' "$R/upstream/wayland-fix/build.sh")
  podman run --rm --userns=keep-id --security-opt label=disable -v "$B:$B" -w "$B/obj-wine64" -e HOME="$B" -e CCACHE_DISABLE=1 \
    "$img" bash -euc "make -o Makefile -j4 dlls/win32u/win32u.so dlls/winex11.drv/winex11.so > build-display.log 2>&1 || { tail -25 build-display.log; exit 1; }
      strip -o $B/win32u.so dlls/win32u/win32u.so; strip -o $B/winex11.so dlls/winex11.drv/winex11.so"
  # Rename into place. A running Office keeps its mapped copy.
  trap '[[ -z $tmp ]] || rm -f -- "$tmp"' EXIT
  for f in win32u winex11; do
    tmp=$(mktemp "$lib/$f.so.XXXXXX")
    install -m755 "$B/$f.so" "$tmp"; mv -f "$tmp" "$lib/$f.so"
    sha256sum "$lib/$f.so" "$lib/$f.so.orig"
  done
)

# Rebuild one module in isolation from pairs of source file and patch name.
# A source file with a directory belongs to another module that shares it.
# Never truncate a mapped DLL.
build_wine_dll() (
  set -e
  local module=$1 file src name=$1.dll
  [[ $1 != *.drv ]] || name=$1
  local -a mounts=()
  local B=$R/shims/build/wayland/work tmp img dll
  shift
  dll=$R/runner/$GE/files/lib/wine/x86_64-windows/$name
  [[ -f $B/obj-wine64/Makefile && -f $dll ]] || { echo 'Run ./setup.sh wayland first' >&2; exit 1; }
  upstream
  grep -qxF "TAG=$GE" "$R/upstream/wayland-fix/build.sh" || exit 1
  B=$(wine_build_dir)
  tmp=$(mktemp -d "$B/$module.XXXXXX")
  trap 'rm -rf -- "$tmp"' EXIT
  mkdir "$tmp/obj"
  while (( $# )); do
    file=${1##*/} src=$B/proton-ge-custom/wine/dlls/$module/$1
    [[ $1 != */* ]] || src=$B/proton-ge-custom/wine/dlls/$1
    patch --batch --fuzz=0 -s -o "$tmp/$file" "$src" < "$R/patches/$2.diff"
    mounts+=(-v "$tmp/$file:$src:ro")
    shift 2
  done
  if [[ $module == ole32 ]]; then
    sed -n '/^static HRESULT findElement(/,/^}/p; /^static HRESULT findTreeParent(/,/^}/p' \
      "$tmp/$file" > "$tmp/storage-lookup.inc"
    cp "$R/tests/outlook-storage.c" "$tmp/"
  fi
  img=$(sed -n 's/^IMG=\([^ ]*\).*/\1/p' "$R/upstream/wayland-fix/build.sh")
  podman run --rm --userns=keep-id --security-opt label=disable -v "$B:$B" \
    "${mounts[@]}" -v "$tmp/obj:$B/obj-wine64/dlls/$module/x86_64-windows" \
    -e module="$module" -e name="$name" -w "$B/obj-wine64" -e HOME="$B" -e CCACHE_DISABLE=1 "$img" bash -ec '
      if [[ $module == ole32 ]]; then
        dir=$(dirname "$1")
        cc -std=c11 -Wall -Werror "$dir/outlook-storage.c" -o "$dir/test-storage"
        "$dir/test-storage"
        echo "Storage lookup tests passed"
      fi
      make -o Makefile -j4 dlls/$module/x86_64-windows/$name > build-$module.log 2>&1 ||
        { tail -25 build-$module.log; exit 1; }
      x86_64-w64-mingw32-strip -o "$1" dlls/$module/x86_64-windows/$name
    ' bash "$tmp/$name"
  [[ -f $dll.orig ]] || cp -p "$dll" "$dll.orig"
  install -m755 "$tmp/$name" "$tmp/ready.dll"
  mv -f "$tmp/ready.dll" "$dll"
  sha256sum "$dll" "$dll.orig"
)

# Direct2D for OneNote and PowerPoint. The other Office apps use the native override from shims/.
onenote() (
  set -e
  local B D dll tmp src img file hash
  B=$(wine_build_dir)
  D=$B/proton-ge-custom/wine/dlls/d2d1
  dll=$R/runner/$GE/files/lib/wine/x86_64-windows/d2d1.dll
  [[ -f $D/effect.c && -f $B/obj-wine64/Makefile && -f $dll ]] || {
    echo 'Run ./setup.sh wayland first' >&2
    exit 1
  }
  upstream
  grep -qxF "TAG=$GE" "$R/upstream/wayland-fix/build.sh" || exit 1
  tmp=$(mktemp -d "$B/onenote.XXXXXX")
  trap 'rm -rf -- "$tmp"' EXIT
  src=$tmp/src
  mkdir -p "$src" "$DL/d2d1-$D2D1_REV"
  cp "$D"/*.{c,h,spec} "$D/Makefile.in" "$D/version.rc" "$src/"
  while read -r hash file; do
    get "https://raw.githubusercontent.com/wine-mirror/wine/$D2D1_REV/dlls/d2d1/$file" "d2d1-$D2D1_REV/$file"
    cp "$DL/d2d1-$D2D1_REV/$file" "$src/$file"
  done < "$R/patches/d2d1-onenote.sha256"
  (cd "$src" && sha256sum -c "$R/patches/d2d1-onenote.sha256")
  for file in onenote effects; do
    patch --batch --fuzz=0 -s -d "$src" -p1 < "$R/patches/d2d1-$file.diff"
  done
  img=$(sed -n 's/^IMG=\([^ ]*\).*/\1/p' "$R/upstream/wayland-fix/build.sh")
  # Compile against the existing SDK without altering the GE source or object files.
  mkdir "$tmp/obj"
  podman run --rm --userns=keep-id --security-opt label=disable -v "$B:$B" \
    -v "$src:$D:ro" -v "$tmp/obj:$B/obj-wine64/dlls/d2d1/x86_64-windows" \
    -w "$B/obj-wine64" -e HOME="$B" -e CCACHE_DISABLE=1 "$img" bash -ec '
      make -o Makefile -j5 dlls/d2d1/x86_64-windows/d2d1.dll > build-d2d.log 2>&1 ||
        { tail -25 build-d2d.log; exit 1; }
      x86_64-w64-mingw32-strip -o "$1" dlls/d2d1/x86_64-windows/d2d1.dll
    ' bash "$tmp/onenote.dll"
  [[ -f "$dll.orig" ]] || cp -p "$dll" "$dll.orig"
  install -m755 "$tmp/onenote.dll" "$tmp/d2d1.dll"
  mv -f "$tmp/d2d1.dll" "$dll"
  touch "$R/runner/$GE/.ms365-d2d1-effects"   # ms365 then selects it for PowerPoint.
  sha256sum "$dll" "$dll.orig"
)

desktop() {
  [[ ! -e "$R/.testing" ]] || { echo "Desktop integration is disabled for testing checkouts" >&2; exit 1; }
  local o="$R/data/prefix/pfx/drive_c/Program Files/Microsoft Office/root/Office16"
  [[ -d $o ]] || { echo "Install Office first" >&2; exit 1; }
  local data=${XDG_DATA_HOME:-$HOME/.local/share} n app exe name mime arg type entry
  local a="$data/applications" i="$data/icons/hicolor/256x256/apps" t g
  local -a types=() defaults=()
  local xml=application/vnd.openxmlformats-officedocument
  t=$(mktemp -d)
  mkdir -p "$a" "$i" "$data/mime/packages"
  install -m644 "$R/tools/ms365-mime.xml" "$data/mime/packages/ms365-mime.xml"
  update-mime-database "$data/mime"
  while read -r n app exe name mime; do
    [ -f "$o/$exe.EXE" ] || continue
    if [[ ${1:-} != associations || ! -s $i/ms365-$app.png ]]; then
      g=$(wrestool -l -t 14 "$o/$exe.EXE" | sed -n 's/.*--name=\([^ ]*\).*/\1/p' | head -1)
      wrestool -x -t 14 -n "$g" -o "$t/$app.ico" "$o/$exe.EXE" 2>/dev/null &&
        magick "$t/$app.ico[$(magick identify -format '%w %s\n' "$t/$app.ico" | sort -rn | head -1 | cut -d' ' -f2)]" "$i/ms365-$app.png"
    fi
    IFS=';' read -ra types <<< "$mime"
    for type in "${types[@]}"; do defaults+=("$type ms365-$app.desktop"); done
    arg=%f
    if [[ $app == outlook ]]; then
      arg=%u
      mime+='x-scheme-handler/mailto;'
    fi
    printf '%s\n' '[Desktop Entry]' Type=Application "Name=Microsoft $name" "Exec=$R/ms365 open $app $arg" "Icon=ms365-$app" \
      'Categories=Office;' "MimeType=$mime" "StartupWMClass=steam_app_36500000$n" > "$a/ms365-$app.desktop"
  done <<APPS
1 word WINWORD Word $xml.wordprocessingml.document;$xml.wordprocessingml.template;application/msword;application/msword-template;application/vnd.ms-word.document.macroEnabled.12;application/vnd.ms-word.template.macroEnabled.12;application/rtf;
2 excel EXCEL Excel $xml.spreadsheetml.sheet;$xml.spreadsheetml.template;application/vnd.ms-excel;application/vnd.ms-excel.sheet.binary.macroEnabled.12;application/vnd.ms-excel.sheet.macroEnabled.12;application/vnd.ms-excel.template.macroEnabled.12;text/csv;text/tab-separated-values;
3 powerpoint POWERPNT PowerPoint $xml.presentationml.presentation;$xml.presentationml.slideshow;$xml.presentationml.template;$xml.presentationml.slide;application/vnd.ms-powerpoint;application/vnd.ms-powerpoint.presentation.macroEnabled.12;application/vnd.ms-powerpoint.slideshow.macroEnabled.12;application/vnd.ms-powerpoint.template.macroEnabled.12;application/vnd.ms-powerpoint.slide.macroEnabled.12;
4 outlook OUTLOOK Outlook application/vnd.ms-outlook;application/x-outlook-template;message/rfc822;text/calendar;text/vcard;
5 onenote ONENOTE OneNote application/onenote;
APPS
  # Links use a hidden entry of their own. With %u the apps above would also get remote files as addresses.
  printf '%s\n' '[Desktop Entry]' Type=Application 'Name=Microsoft 365 link' "Exec=$R/ms365 open-uri %u" Icon=ms365-word \
    NoDisplay=true 'MimeType=x-scheme-handler/ms-word;x-scheme-handler/ms-excel;x-scheme-handler/ms-powerpoint;' > "$a/ms365-link.desktop"
  for app in word excel powerpoint; do defaults+=("x-scheme-handler/ms-$app ms365-link.desktop"); done
  update-desktop-database "$a"
  if [[ ${1:-} == associations ]]; then
    for entry in "${defaults[@]}"; do
      gio mime "${entry% *}" "${entry##* }"
    done
  fi
  mkdir -p ~/.local/bin
  rm -rf "${t:?}"; ln -sf "$R/ms365" ~/.local/bin/ms365; kbuildsycoca6 >/dev/null 2>&1 || true; ls "$a"/ms365-*.desktop
}

case "${1:-}" in outlook-home) outlook_home;; pdf|undo-pdf) pdf "$1";; test-shaders) test_shaders;; test-http) test_http;; test-video) test_video;; chat) chat;; teams|undo-teams) teams "$@";; automation) automation;; office-api) office_api;; onenote) onenote;; text) build_text;; toast) build_toast;; drag) ole32_shim;; powerpoint-video) powerpoint_video;; display) build_display;; powerpoint) powerpoint;; redraw) redraw;; test-redraw) redraw test;; upstream) upstream;; fetch) fetch;; shims) shims;; wayland) wayland;; winefix) winefix;; desktop|associations) desktop "$1";; all) fetch; shims;; *) sed -n 2,29p "$0";; esac
