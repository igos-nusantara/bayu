# Island Fase 2 — Roadmap Hardware & System Event Bus

Dimulai setelah Tahap 11 selesai. Prinsip: satu komponen presentasi generik
(`TransientPill`) yang hanya menggambar view data, plus adapter event sistem
yang mengisi data tersebut lewat D-Bus/CLI. Tidak ada akses D-Bus langsung
dari widget.

## 1. `TransientPill` (komponen generik)

- Satu primitif pill untuk notifikasi singkat/transient di Dynamic Island.
- Menerima: ikon/aksen, judul, subjudul opsional, progres opsional, aksi
  opsional (maksimal satu tombol), dan durasi tampil.
- Mengatur prioritas, antrean, auto-dismiss, serta interaksi hover/klik
  lewat callback generik.
- Menjadi basis untuk semua adapter di bawah agar tidak ada duplikasi view.

## 2. Integrasi D-Bus

| Domain | Sumber D-Bus | Event / aksi |
|---|---|---|
| **UPower** | `org.freedesktop.UPower` | Perubahan charger (colok/lepas), level baterai, status pengisian; pill charging/battery low. |
| **udisks2** | `org.freedesktop.UDisks2` | Drive/USB baru terdeteksi, tombol **Buka** dan **Eject** lewat `Filesystem.Mount` / `Drive.Eject`. |
| **BlueZ** | `org.bluez` | Baterai TWS/headset via `org.bluez.Battery1`, muncul saat perangkat tersambung. |
| **NetworkManager** | `org.freedesktop.NetworkManager` | Status koneksi/Wi-Fi berubah, SSID tersambung/terputus, aksi cepat bila perlu. |
| **PipeWire** | `org.freedesktop.portal` / manager audio | Perubahan output default, mute/unmute output dan mikrofon; pill volume/mic. |

## 3. Event sistem lain

- **Screenshot Quick-Drop**: setelah screenshot diambil, tampilkan pill preview
  sementara dengan aksi cepat (buka lokasi/salin/buang sesuai kontrak CLI).
- **Caps Lock**: indikator singkat saat Caps Lock aktif/nonaktif (via EVDEV/
  XKB atau hook sesi), auto-dismiss.
- **Hook CLI**: entrypoint kecil (mis. `bayu-island emit <event> [payload]`)
  agar skrip, keybinding, dan layanan eksternal bisa memicu `TransientPill`
  tanpa menulis D-Bus langsung.

## 4. Urutan implementasi

1. `TransientPill` + registry event generik dan test unit.
2. Adapter CLI hook dan Screenshot Quick-Drop.
3. UPower + Caps Lock (event paling sering).
4. udisks2, BlueZ, NetworkManager.
5. PipeWire output/mic mute.

## 5. Batasan

- Semua adapter gagal diam-diam bila service D-Bus tidak tersedia.
- Tidak menambah dependensi baru bila API D-Bus/CLI yang ada sudah cukup.
- Prioritas pill mengikuti aturan Dynamic Island yang sudah berjalan dan
  tidak boleh menutupi kartu aktif.
