#!/bin/sh
# Regenerates lib/ui/src/ui/fonts. The LVGL fonts contain ASCII only; ours add the
# Latin-1 letters (umlauts) and just the icons we use.
#
# Needs Node.js. Usage: scripts/generate_fonts.sh <lvgl source directory>
# (Git checkout of the LVGL version in platformio.ini; the PlatformIO package does not
# contain the font files.)
#
# Fonts: Montserrat and Font Awesome 5 Free, both SIL Open Font License 1.1.
set -eu

src="$(cd "$1" && pwd)/scripts/generators/built_in_font"
cd "$(dirname "$0")/../lib/ui/src/ui/fonts"

letters="0x20-0x7E,0xA0-0xFF,0x2022,0x2026"
icons="61452,61453,61459,61461,61465,61512,61515,61516,61517,61521,61523,61524,61543"
icons="$icons,61553,62099,61671,61931,62016,62017,62018,62019,62020,61724,62212,62810,63650"
large_icons="61452,61453,61459,61515,61517,61523,61524,61543,61723,61735,61736,62008,62038,62099"
# Pen, bin, and the pictures to choose from for a device (storage/device_config.h).
large_icons="$large_icons,62212,62189,61881,61649,61978,61554,61749,62788"
# Dice for the places of the programs, from one to six.
large_icons="$large_icons,62757,62760,62759,62756,62755,62758"
# Steps of a program: forwards, backwards, wait, stop, light, blink, color, sound, repeat, forever,
# more, other, get on, get off, load, unload.
step_icons="61537,61536,62036,61517,61675,61829,61713,61480,61561,62772,61761,61742"
step_icons="$step_icons,62004,62723,62566,62622"

# The tool records file paths in its output, so work with bare names.
cp "$src/Montserrat-Medium.ttf" "$src/FontAwesome5-Solid+Brands+Regular.woff" .
trap 'rm -f ./*.ttf ./*.woff' EXIT

convert() {
  npx --yes lv_font_conv@1.5.3 --no-compress --no-prefilter --bpp 4 --format lvgl \
    --force-fast-kern-format --lv-include lvgl.h "$@"
}

for size in 14 20; do
  convert --size $size -o lpu_font_$size.c \
    --font Montserrat-Medium.ttf -r "$letters" \
    --font "FontAwesome5-Solid+Brands+Regular.woff" -r "$icons"
done
convert --size 40 -o lpu_icons_40.c \
  --font "FontAwesome5-Solid+Brands+Regular.woff" -r "$large_icons"
convert --size 24 -o lpu_icons_24.c \
  --font "FontAwesome5-Solid+Brands+Regular.woff" -r "$step_icons"
