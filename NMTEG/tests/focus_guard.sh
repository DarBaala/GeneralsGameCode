# sh NMTEG/tests/focus_guard.sh <folder for the output> [-v] : see focus_guard.cpp. ROOT = another source tree, for a comparison.
here=$(cd "$(dirname "$0")" && pwd -W); root=${ROOT:-$here/../..}; mkdir -p "$1"; out=$(cd "$1" && pwd -W)
tr -d '\r' < "$root/Core/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp" | sed -n \
	-e '/^static bool _DisplayModeChanged/,/^void DX8Wrapper::Set_Display_Mode_Active/p' > "$out/a.inc"
tr -d '\r' < "$root/Core/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp" | sed -n -e '/^void DX8Wrapper::Set_Display_Mode_Active/,/^}/p' | tail -n +2 > "$out/b.inc"
tr -d '\r' < "$root/Core/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp" | sed -n -e '/^void DX8Wrapper_Set_Display_Mode_Active/,/^}/p' \
	-e '/^bool DX8Wrapper::Get_Desktop_Size/,/^}/p' -e '/^unsigned long long DX8Wrapper_Get/,/^}/p' -e '/^void DX8Wrapper_Describe/,/^}/p' > "$out/c.inc"
cat "$out/a.inc" "$out/b.inc" "$out/c.inc" > "$out/display_mode.inc"
grep -q "::Get_Desktop_Size" "$out/display_mode.inc" && has=-DHAS_DESKTOP_SIZE
MSYS2_ARG_CONV_EXCL="*" cl -nologo $has -EHsc -std:c++17 -W3 -I "$here/stub" -I "$out" -I "$root/Core/GameEngine/Include" -I "$root/Core/GameEngine/Source/Common/System" \
	-Fo"$out/" -Fe"$out/focus_guard.exe" "$here/focus_guard.cpp" user32.lib || exit 1
"$out/focus_guard.exe" $2
