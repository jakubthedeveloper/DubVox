#!/usr/bin/env bash
# Downloads the platform datasheets and turns them into searchable text.
# The PDFs are third-party material: they stay local and are ignored by git.
#
#   tools/platform-docs.sh fetch     download missing PDFs into docs/platform/sources/
#   tools/platform-docs.sh extract   write docs/platform/text/<name>.txt with page markers
#   tools/platform-docs.sh page <name> <page>   render one PDF page to docs/platform/pages/<name>-p<page>.png
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SOURCES="$ROOT/docs/platform/sources"
TEXT="$ROOT/docs/platform/text"
PAGES="$ROOT/docs/platform/pages"

# name|url
DOCS=(
  "esp32-a1s-specification-v2.3|https://raw.githubusercontent.com/johnradford49/ESP32-Audio-Kit/main/Specifications/esp32-a1s_v2.3_specification.pdf"
  "esp32-audio-kit-v2.2-schematic|https://raw.githubusercontent.com/johnradford49/ESP32-Audio-Kit/main/esp32-audio-kit_v2.2_sch.pdf"
  "es8388-datasheet|https://www.armdesigner.com/download/ES8388_datasheet.pdf"
  "es8388-user-guide|https://dl.radxa.com/rock2/docs/hw/ds/ES8388%20user%20Guide.pdf"
  "esp32-datasheet|https://documentation.espressif.com/esp32_datasheet_en.pdf"
  "esp32-technical-reference-manual|https://documentation.espressif.com/esp32_technical_reference_manual_en.pdf"
  "ads7830-datasheet|https://www.ti.com/lit/ds/symlink/ads7830.pdf"
)

fetch() {
  mkdir -p "$SOURCES"
  for entry in "${DOCS[@]}"; do
    local name="${entry%%|*}" url="${entry#*|}" target="$SOURCES/${entry%%|*}.pdf"
    if [[ -s "$target" ]]; then echo "have   $name"; continue; fi
    curl -fsSL --max-time 300 -A "Mozilla/5.0" -o "$target.part" "$url"
    if [[ "$(head -c 4 "$target.part")" != "%PDF" ]]; then
      rm -f "$target.part"; echo "FAILED $name: not a PDF ($url)" >&2; exit 1
    fi
    mv "$target.part" "$target"; echo "got    $name"
  done
}

extract() {
  mkdir -p "$TEXT"
  for pdf in "$SOURCES"/*.pdf; do
    local name; name="$(basename "$pdf" .pdf)"
    pdftotext -layout "$pdf" - |
      awk 'BEGIN { page = 1; print "=== page 1 ===" }
           { n = split($0, parts, "\f")
             for (i = 1; i <= n; i++) {
               if (i > 1) { page++; print "=== page " page " ===" }
               print parts[i] } }' > "$TEXT/$name.txt"
    echo "text   $name ($(grep -c '^=== page' "$TEXT/$name.txt") pages)"
  done
}

page() {
  local name="$1" number="$2"
  mkdir -p "$PAGES"
  pdftoppm -r 200 -png -singlefile -f "$number" -l "$number" "$SOURCES/$name.pdf" "$PAGES/$name-p$number"
  echo "$PAGES/$name-p$number.png"
}

case "${1:-}" in
  fetch) fetch ;;
  extract) extract ;;
  page) page "${2:?document name}" "${3:?page number}" ;;
  *) echo "usage: $0 fetch|extract|page <name> <page>" >&2; exit 2 ;;
esac
