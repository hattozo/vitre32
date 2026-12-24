#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copies themes, color schemes, wallpapers and pictures from a SerenityOS
# source tree:
#   Tools/ImportSerenityThemes.sh path/to/serenity
set -eu
source=$1/Base/res
target=$(cd "$(dirname "$0")/.." && pwd)/Base/Res

mkdir -p "$target/Themes" "$target/ColorSchemes" "$target/Wallpapers" "$target/Graphics"
for theme in "$source"/themes/*.ini; do
    case ${theme##*/} in
    Default.ini) ;; # Vitre32 has its own copy
    # These need window frames of their own.
    "Redmond Glass.ini" | "Redmond Plastic.ini") ;;
    *) cp "$theme" "$target/Themes/" ;;
    esac
done
cp "$source"/color-schemes/*.ini "$target/ColorSchemes/"
cp "$source/wallpapers/grid.png" "$target/Wallpapers/Grid.png"
cp "$source/wallpapers/sunset-retro.png" "$target/Wallpapers/Sunset Retro.png"
cp "$source/wallpapers/tile.png" "$target/Wallpapers/Tile.png"
cp "$source/graphics/monitor.png" "$target/Graphics/Monitor.png"
