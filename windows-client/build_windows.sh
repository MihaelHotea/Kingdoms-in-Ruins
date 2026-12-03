#!/bin/bash
# Builds the Kingdoms in Ruins client for Windows and puts everything it needs
# into one folder (KingdomsInRuins/), so it runs on any Windows PC without installing anything.
#
# Needs MSYS2 with:  pacman -S mingw-w64-ucrt-x86_64-gtk3 mingw-w64-ucrt-x86_64-pkgconf
# Run it from an MSYS2 "UCRT64" shell:   bash build_windows.sh
set -e
export PATH=/ucrt64/bin:/usr/bin:$PATH
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../client/client.c"
OUT="$HERE/KingdomsInRuins"

rm -rf "$OUT"
mkdir -p "$OUT/bin"

echo "Compiling..."
gcc -O2 -Wall -Wextra "$SRC" -o "$OUT/bin/KingdomsInRuins.exe" $(pkg-config --cflags --libs gtk+-3.0) -lws2_32 -liphlpapi -mwindows

echo "Copying the DLLs it needs..."
ldd "$OUT/bin/KingdomsInRuins.exe" | grep -i "/ucrt64/" | awk '{print $3}' | sort -u | while read -r dll; do
    cp "$dll" "$OUT/bin/"
done

echo "Copying GTK's data files..."
mkdir -p "$OUT/share/glib-2.0/schemas" "$OUT/share/icons" "$OUT/lib/gdk-pixbuf-2.0/2.10.0/loaders"
cp /ucrt64/share/glib-2.0/schemas/gschemas.compiled "$OUT/share/glib-2.0/schemas/"
cp -r /ucrt64/share/icons/hicolor "$OUT/share/icons/" 2>/dev/null || true
cp /ucrt64/lib/gdk-pixbuf-2.0/2.10.0/loaders/*png* "$OUT/lib/gdk-pixbuf-2.0/2.10.0/loaders/" 2>/dev/null || true
for loader in "$OUT"/lib/gdk-pixbuf-2.0/2.10.0/loaders/*.dll; do      # the loader's own DLLs
    [ -f "$loader" ] && ldd "$loader" | grep -i "/ucrt64/" | awk '{print $3}' | while read -r dll; do
        [ -f "$OUT/bin/$(basename "$dll")" ] || cp "$dll" "$OUT/bin/"
    done
done
(cd "$OUT" && GDK_PIXBUF_MODULEDIR=lib/gdk-pixbuf-2.0/2.10.0/loaders \
    /ucrt64/bin/gdk-pixbuf-query-loaders.exe lib/gdk-pixbuf-2.0/2.10.0/loaders/*.dll \
    > lib/gdk-pixbuf-2.0/2.10.0/loaders.cache 2>/dev/null) || true

cat > "$OUT/Joaca Kingdoms in Ruins.bat" <<'EOF'
@echo off
rem Porneste jocul. Optional: "Joaca Kingdoms in Ruins.bat" Irina 192.168.1.20
start "" "%~dp0bin\KingdomsInRuins.exe" %*
EOF

cp "$HERE/CITESTE-MA.txt" "$OUT/"

echo "Done: $OUT"
du -sh "$OUT"
