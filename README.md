# Pantum CM1150 / CM1155 Series macOS CUPS Driver

Native macOS CUPS printer driver (PPD + Universal Binary `arm64`/`x86_64` raster filter) reverse-engineered from `Pantum CM1150-CM1155 Series Windows Driver V1.0.29.exe`.

## Reverse-Engineering Summary

From `PRINTER/CM1150PR.inf`, `PRINTER/PTEWS.inf`, and `PRINTER/x64/Driver/cm1150PCL6dr.dll`:
- **Supported Models & USB IDs**:
  - Pantum CM1150ADN Series (`VID_232B`, `PID_A434`)
  - Pantum CM1155ADN Series (`VID_232B`, `PID_A438`)
- **Wire Protocol**: Pantum `@PJL` job header (`@PJL EP`, `RENDERMODE`, `LCOLORMODEL`, `PAPER`, `DUPLEX`, `BINDING`, `PAPERTYPE`, `DENSITY`, `TONERMODULUS`) followed by **HP-PCL XL 3.0** (`BeginSession`, `OpenDataSource`, `VendorUnique`, `BeginPage`, `SetColorSpace`, `BeginImage`/`ReadImage`/`EndImage` with per-scanline PackBits RLE, `EndPage`, `CloseDataSource`, `EndSession`, `@PJL EOJ`), with `0xA5` wire-byte XOR framing.
- **Pipeline**: macOS `cgpdftoraster` → `rastertopantum` (`application/vnd.cups-raster` → PCL-XL) → USB / TCP Port 9100.

## Build & Install

```bash
./install.sh
```

This builds `build/rastertopantum` as a macOS Universal Binary (`arm64` + `x86_64`) and installs:
- Filter: `/Library/Printers/Pantum/CM1155/Filter/rastertopantum`
- PPD: `/Library/Printers/PPDs/Contents/Resources/Pantum-CM1150-CM1155.ppd`

## Adding the Printer on macOS

### Recommended (Network / TCP 9100)
Pantum's raw TCP 9100 daemon keeps the TCP socket open for ~90 seconds after `@PJL EOJ` instead of closing immediately, which causes CUPS's default `waiteof=true` to stay stuck on *"Waiting for printer to finish."* Add `?waiteof=false` to the URI (also applied automatically to existing Pantum queues by `./install.sh`):

```bash
lpadmin -p Pantum_CM1155 -E \
  -v "socket://<PRINTER_IP>/?waiteof=false" \
  -P /Library/Printers/PPDs/Contents/Resources/Pantum-CM1150-CM1155.ppd
```

### Via System Settings GUI
1. Open **System Settings → Printers & Scanners → Add Printer**.
2. Select your Pantum CM1150/CM1155 via **USB**, or add by **IP** using **HP Jetdirect - Socket** (port 9100).
3. In **Use**, choose **Select Software...** and pick **Pantum CM1150/CM1155 Series PCL6 (macOS)**.
4. If added over IP Socket, re-run `./install.sh` (or update the URI with `lpadmin -p <queue> -v "socket://<PRINTER_IP>/?waiteof=false"`) so completed jobs clear from the print queue immediately.

## Uninstall

```bash
./uninstall.sh
```

> **Note**: This package covers **printing** only (scanner WIA/TWAIN components from the Windows package are not ported).
