#!/bin/bash
set -euo pipefail

echo "Removing Pantum CM1150/CM1155 macOS driver (requires sudo)..."
sudo rm -f "/Library/Printers/Pantum/CM1155/Filter/rastertopantum"
sudo rmdir "/Library/Printers/Pantum/CM1155/Filter" 2>/dev/null || true
sudo rmdir "/Library/Printers/Pantum/CM1155" 2>/dev/null || true
sudo rmdir "/Library/Printers/Pantum" 2>/dev/null || true
sudo rm -f "/Library/Printers/PPDs/Contents/Resources/Pantum-CM1150-CM1155.ppd"
echo "Uninstall complete."
