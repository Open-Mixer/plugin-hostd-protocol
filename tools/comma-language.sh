#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A process language whose decimal sign is a comma, made for a test: a host is in one as soon as a plugin with a Qt or a
# GTK window calls setlocale(LC_ALL, "") on a Catalan, German or French desktop, and a test image has no such language.
#
#   comma-language.sh <directory>
#
# The language "comma" is written into <directory>; a program started with LOCPATH=<directory> LC_ALL=comma has it after
# its setlocale(LC_ALL, ""). Exit 2 with "NOT RUN: <why>" where it cannot be made: the caller's test is then not judged,
# and never green. Installed (pkg-config --variable=commalanguage plugin-hostd-protocol), for the tests of every host.
set -eu
[ $# = 1 ] && [ -d "$1" ] || { echo "usage: $0 <directory>" >&2; exit 2; }
dir=$(cd "$1" && pwd)
for tool in localedef locale; do
    command -v $tool >/dev/null || { echo "NOT RUN: no $tool, which the C library's own package brings: no language with a decimal comma" >&2; exit 2; }
done
cat > "$dir/comma.src" <<'SRC'
comment_char %
escape_char /

LC_NUMERIC
decimal_point ","
thousands_sep "."
grouping 3;3
END LC_NUMERIC
SRC
cat > "$dir/comma.charmap" <<'MAP'
<code_set_name> ANSI_X3.4-1968
<comment_char> %
<escape_char> /
<mb_cur_min> 1
<mb_cur_max> 1
CHARMAP
<U0000>..<U007F>     /x00         ASCII
END CHARMAP
MAP
# localedef warns of every other category, which it fills with the C language's, and says so in its exit code: what
# counts is what a program sees
localedef -c -i "$dir/comma.src" -f "$dir/comma.charmap" "$dir/comma" > "$dir/comma.log" 2>&1 || true
sign=$(LOCPATH="$dir" LC_ALL=comma locale decimal_point 2>/dev/null || true)
[ "$sign" = "," ] || { echo "NOT RUN: the language made has the decimal sign '$sign', not a comma: $(tail -n 1 "$dir/comma.log")" >&2; exit 2; }
