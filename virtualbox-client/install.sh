#!/bin/bash
# Kingdoms in Ruins - installs the game client in this Ubuntu (for example the VirtualBox machine).
#
# Run it once, from the game's CD:   bash /media/$USER/KINGDOMS/install.sh
#
# It copies the files to ~/kingdoms-in-ruins, installs gcc and GTK 3 if they are missing
# (that asks for your Ubuntu password), and compiles client.c into ./client.
# If compiling is not possible, it uses client-prebuilt: the same client.c, compiled on Ubuntu 24.04.

HERE="$(cd "$(dirname "$0")" && pwd)"
DEST="$HOME/kingdoms-in-ruins"

echo "== Kingdoms in Ruins: installing the client in $DEST"
mkdir -p "$DEST" || exit 1
cp "$HERE/client.c" "$HERE/CITESTE-MA.txt" "$HERE/client-prebuilt" "$DEST/" || exit 1
chmod u+w "$DEST"/*                     # files copied from a CD are read-only
cd "$DEST" || exit 1

have_tools() {
    command -v gcc >/dev/null && command -v pkg-config >/dev/null && pkg-config --exists gtk+-3.0
}

if ! have_tools; then
    echo "== gcc and GTK 3 are missing: installing them (type your Ubuntu password if asked)"
    sudo apt-get update > /tmp/kir-apt.log 2>&1
    if grep -qE "no longer has a Release file|does not have a Release file|404 +Not Found" /tmp/kir-apt.log; then
        # An Ubuntu version that is no longer supported (like 25.04): its packages moved to old-releases.
        echo
        echo "This Ubuntu ($(lsb_release -sd 2>/dev/null)) is no longer supported, so apt cannot find its packages."
        echo "They are still on old-releases.ubuntu.com. The old apt settings are kept as *.bak files."
        read -r -p "Switch apt to old-releases.ubuntu.com? [y/n] " answer
        if [ "$answer" = "y" ] || [ "$answer" = "Y" ]; then
            for f in /etc/apt/sources.list /etc/apt/sources.list.d/*.list /etc/apt/sources.list.d/*.sources; do
                [ -f "$f" ] && grep -qE "archive\.ubuntu\.com|security\.ubuntu\.com" "$f" || continue
                sudo cp "$f" "$f.bak"
                sudo sed -i -E 's#https?://([a-z]+\.)?archive\.ubuntu\.com#http://old-releases.ubuntu.com#g;
                                s#https?://security\.ubuntu\.com#http://old-releases.ubuntu.com#g' "$f"
            done
            sudo apt-get update > /tmp/kir-apt.log 2>&1
        fi
    fi
    sudo apt-get install -y gcc libgtk-3-dev pkg-config || echo "== Could not install them (see the messages above)."
fi

if have_tools && gcc -O2 client.c -o client $(pkg-config --cflags --libs gtk+-3.0) -lm; then
    echo "== Compiled client.c into ./client"
else
    echo "== Could not compile here, so I use the ready-made client (built from the same client.c)."
    cp client-prebuilt client
fi
chmod +x client client-prebuilt

if ldd ./client | grep -q "not found"; then
    echo "== GTK 3 is missing, the window cannot open. Install it with:  sudo apt install libgtk-3-0t64"
fi

echo
echo "Done! First start the server on Windows (py server.py), then here, one terminal per player:"
echo "   cd ~/kingdoms-in-ruins"
echo "   ./client Alice"
echo "and in a second terminal:"
echo "   cd ~/kingdoms-in-ruins"
echo "   ./client Bob"
