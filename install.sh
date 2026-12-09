#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
FILTER_DIR="/Library/Printers/Pantum/CM1155/Filter"
PPD_DIR="/Library/Printers/PPDs/Contents/Resources"

echo "Building rastertopantum (Universal Binary: arm64 + x86_64)..."
make -C "$SCRIPT_DIR"

echo "Installing filter to $FILTER_DIR (requires sudo)..."
sudo mkdir -p "$FILTER_DIR"
sudo cp "$SCRIPT_DIR/build/rastertopantum" "$FILTER_DIR/rastertopantum"
sudo chown root:wheel "$FILTER_DIR/rastertopantum"
sudo chmod 0755 "$FILTER_DIR/rastertopantum"

echo "Installing PPD to $PPD_DIR..."
sudo mkdir -p "$PPD_DIR"
sudo cp "$SCRIPT_DIR/ppd/Pantum-CM1150-CM1155.ppd" "$PPD_DIR/Pantum-CM1150-CM1155.ppd"
sudo chown root:wheel "$PPD_DIR/Pantum-CM1150-CM1155.ppd"
sudo chmod 0644 "$PPD_DIR/Pantum-CM1150-CM1155.ppd"

echo "Updating any existing Pantum socket:// CUPS queues with waiteof=false..."
while IFS= read -r line; do
    if [[ "$line" == *"socket://"* ]]; then
        uri="socket://${line#*socket://}"
        uri="${uri%%[[:space:]]*}"
        prefix="${line%%socket://*}"
        # Extract queue name from "device for QUEUE: " or "用于QUEUE的设备："
        queue="$(printf '%s' "$prefix" | sed -E 's/^device for //; s/^用于//; s/的设备[:：][[:space:]]*$//; s/[:：][[:space:]]*$//')"
        ppd="/etc/cups/ppd/${queue}.ppd"
        if [[ -n "$queue" && -f "$ppd" ]] && grep -q "Pantum CM1150/CM1155" "$ppd" 2>/dev/null; then
            if [[ "$uri" != *"waiteof="* ]]; then
                sep="?"
                [[ "$uri" == *"?"* ]] && sep="&"
                new_uri="${uri}${sep}waiteof=false"
                echo "  Updating $queue -> $new_uri"
                lpadmin -p "$queue" -v "$new_uri" || sudo lpadmin -p "$queue" -v "$new_uri"
            fi
        fi
    fi
done < <(lpstat -v 2>/dev/null || true)

echo ""
echo "Installation complete!"
echo "Next steps (if you haven't added the printer yet):"
echo "  Option A (Command line for IP / Jetdirect Socket - recommended, sets waiteof=false):"
echo "    lpadmin -p Pantum_CM1155 -E -v 'socket://<PRINTER_IP>/?waiteof=false' -P '$PPD_DIR/Pantum-CM1150-CM1155.ppd'"
echo "  Option B (System Settings GUI):"
echo "    1. Open System Settings -> Printers & Scanners -> Add Printer"
echo "    2. Select USB, or IP -> HP Jetdirect - Socket (port 9100), Choose 'Pantum CM1150/CM1155 Series PCL6 (macOS)'"
echo "    3. Re-run ./install.sh once so socket://... gets '?waiteof=false' (prevents queue from waiting 90s after each job)"
