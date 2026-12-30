# MicClean Studio

Aplikasi native Windows (C++17, GUI + CLI) yang mengubah mic array bawaan laptop — *Microphone Array (Senary Audio)*, 48 kHz — menjadi suara kelas studio: hangat, berisi, bebas noise, dan bebas cempreng. Tanpa virtual cable dan tanpa install driver.

[![Showcase](https://img.shields.io/badge/showcase-joelhkbn.github.io%2Fmicclean--studio-38bdf8)](https://joelhkbn.github.io/micclean-studio/)
[![Download](https://img.shields.io/badge/download-Releases-34d399)](https://github.com/joelhkbn/micclean-studio/releases/latest)
[![Platform](https://img.shields.io/badge/Windows-10%2F11%20%C2%B7%2064%20%26%2032--bit-94a1b0)](#build)

**Showcase online:** https://joelhkbn.github.io/micclean-studio/ — demo before/after, fitur, galeri screenshot, dan cara pakai.
**Download:** [GitHub Releases](https://github.com/joelhkbn/micclean-studio/releases/latest) — `MicClean.exe` (64-bit) dan `MicClean-x86.exe` (32-bit).

![Tampilan MicClean Studio](demo/screenshot.png)

## Daftar isi

- [Fitur](#fitur)
- [Mulai cepat (GUI)](#mulai-cepat-gui) — termasuk [Rekaman](#rekaman)
- [Preset](#preset)
- [CLI](#cli)
- [Build](#build)
- [Struktur proyek](#struktur-proyek)
- [Showcase (GitHub Pages)](#showcase-github-pages)
- [Demo before/after](#demo-beforeafter)
- [Catatan & batasan](#catatan--batasan)

## Fitur

- **Pembersihan noise dua lapis** — RNNoise (Xiph) + spectral suppressor yang mengikuti profil noise ruangan hasil kalibrasi.
- **Rantai vokal studio** — 4-band studio EQ anti-cempreng (Hangat/Low +4 dB, Mud −2 dB, Cempreng/Harsh −5 dB, Udara/Air −2 dB), de-esser, warmth saturator, noise gate, compressor, limiter −1 dBFS.
- **Kalibrasi ruangan** — rekam 2,5 detik hening; noise floor terukur dipakai spectral suppressor dan gate diset otomatis (floor + 8 dB, dibatasi −60…−35 dB).
- **Monitor headphone** + **rekaman 24-bit WAV** (raw dan processed) tanpa virtual cable. Saat merekam, GUI menampilkan nama file, tipe (WAV 24-bit, 48 kHz mono) dan foldernya; setelah selesai, path lengkap muncul di baris status dan bisa diklik untuk membuka folder dengan file terpilih.
- **Folder simpan bisa dipindah** — menu **⋯** menampilkan folder rekaman aktif dan punya opsi *Pilih folder rekaman...* (dialog folder Windows) serta *Pakai folder default*; pilihan tersimpan di pengaturan.
- **Tampilan modern borderless** — spectrum analyzer 48 band, meter level & gain reduction, indikator VAD, preset sekali klik, slider untuk setiap tahap, tombol Bypass (tahan untuk mendengar mic mentah).
- **4 preset** — Studio Vokal (default), Podcast, Noise Berat, Rekaman Bersih.
- **System tray & auto start** — tombol minimize (—) menyembunyikan jendela ke system tray dan proses tetap berjalan. Menu **⋯** di header (dan klik kanan ikon tray) berisi *Mulai otomatis dengan Windows*, *Buka folder rekaman*, *Sembunyikan ke tray*, dan *Keluar*. Saat auto start aktif, MicClean terdaftar di startup Windows (`HKCU\...\Run`), terbuka langsung di tray, dan mic langsung aktif.
- **64-bit & 32-bit** — `dist\MicClean.exe` (x64) dan `dist\MicClean-x86.exe` (32-bit, jalan di Windows 32-bit maupun 64-bit).
- **Mode offline** — proses file WAV apa pun (PCM 8/16/24/32, float 32/64, mono/stereo, rate apa pun) ke 24-bit/16-bit/float.
- **Self-test numerik** — 18 pemeriksaan DSP bawaan (`--selftest`).

## Mulai cepat (GUI)

1. Jalankan `dist\MicClean.exe`.
2. Klik **Kalibrasi Ruangan**, diam ±2,5 detik. Status di bawah preset akan menampilkan noise floor dan gate menyesuaikan otomatis.
3. Klik **Start** — indikator berubah menjadi LIVE dan analyzer mulai bergerak.
4. Pilih preset (**Studio Vokal**, **Podcast**, **Noise Berat**, **Rekaman Bersih**) atau geser slider sesuai selera.
5. Nyalakan **Monitor** untuk mendengar hasil langsung lewat headphone/speaker, dan klik **Rekam** untuk mulai merekam. Baris status (kiri bawah) langsung menampilkan nama file + `WAV 24-bit, 48 kHz mono` + foldernya; setelah Rekam dihentikan, status berubah jadi *Rekaman tersimpan* dengan path lengkap — klik baris status itu untuk membuka folder dengan file terpilih.
6. Tahan tombol **Bypass** untuk membandingkan dengan suara mic mentah.
7. Klik **⋯** di pojok kanan atas: terlihat folder rekaman aktif, plus opsi *Mulai otomatis dengan Windows*, *Pilih folder rekaman...*, *Buka folder rekaman*, *Pakai folder default* (muncul kalau folder sudah dipindah), *Sembunyikan ke tray*, dan *Keluar*. Tombol **—** juga menyembunyikan jendela ke tray; klik ikon tray untuk membuka lagi, klik kanan untuk menu cepat (Buka, Mulai/Stop, Monitor, auto start, folder rekaman, Keluar).

### Rekaman

- **Lokasi default:** folder `recordings\` di sebelah `MicClean.exe` (fallback `%USERPROFILE%\Music\MicClean` bila folder exe tidak bisa ditulis).
- **Nama file:** `micclean-YYYYMMDD-HHMMSS.wav` (tanggal & jam lokal saat Rekam ditekan).
- **Format:** WAV PCM 24-bit, 48 kHz, mono — hasil rantai DSP lengkap (setelah limiter).
- **Pindah folder:** menu **⋯ → Pilih folder rekaman...** → pilih folder → tersimpan di `%APPDATA%\MicClean\settings.ini` (`recordings_dir`). Kembalikan kapan saja lewat **⋯ → Pakai folder default**. Folder rekaman juga bisa dibuka dari menu tray.
- Pengaturan lain ada di `%APPDATA%\MicClean\settings.ini`, profil kalibrasi di `%APPDATA%\MicClean\calibration.dat`.

## Preset

Empat preset siap pakai; semua tahap tetap bisa di-toggle dan di-slider setelahnya.

| Preset | Cocok untuk | Karakter |
|---|---|---|
| **Studio Vokal** | Default mic laptop | RNNoise 90%, spectral 60%, EQ hangat & anti-cempreng, makeup +6 dB |
| **Podcast** | Ngobrol panjang | Lebih natural, kompresi ringan, makeup +5 dB |
| **Noise Berat** | Kipas/AC/keramaian | RNNoise 96%, spectral 85%, gate lebih agresif, makeup +5 dB |
| **Rekaman Bersih** | Rekaman netral | Gate lembut, makeup +4 dB |

Slider yang tersedia: RNNoise, Spectral Floor, Hangat (Low), Mud, Cempreng (Harsh), Udara (Air), De-esser Threshold & Ratio, Gate Threshold, Compressor Threshold/Ratio/Makeup, Input Gain, Output Gain.

## CLI

```
MicClean.exe                         Buka GUI
MicClean.exe --process in.wav out.wav [opsi]
MicClean.exe --calibrate [file]      Rekam 2,5 dtk hening, simpan profil noise
MicClean.exe --list-devices          Daftar mic & output
MicClean.exe --capture-test <dtk> [--out folder] [--preset id] [--calibration file] [--device <nama>] [--monitor]
MicClean.exe --tray                  Buka langsung tersembunyi di system tray
MicClean.exe --autostart             Dipakai auto start Windows: buka di tray + langsung aktif
MicClean.exe --selftest              Uji numerik DSP (exit 0 = lulus)
MicClean.exe --help
```

Contoh:

```bat
:: Kalibrasi ruangan ke file tertentu
MicClean.exe --calibrate profil.dat

:: Proses WAV offline dengan preset Studio Vokal + profil kalibrasi
MicClean.exe --process rekaman.wav bersih.wav --preset studio --calibration profil.dat

:: Atur manual: RNNoise 95%, spectral 70%, gate -42 dB, output 16-bit
MicClean.exe --process in.wav out.wav --noise 95 --spectral 70 --gate -42 --bits 16

:: Uji live 10 detik sambil monitor
MicClean.exe --capture-test 10 --preset podcast --monitor

:: Buka GUI langsung di tray (tanpa jendela)
MicClean.exe --tray
```

Opsi `--process` lengkap: `--preset studio|podcast|noise|recording`, `--calibration <file>`, `--noise 0..100`, `--spectral 0..100`, `--warmth/--mud/--harsh/--air/--deess/--gate/--comp/--makeup/--input-gain/--output-gain <dB>`, `--deess-ratio <n>`, `--no-comp`, `--no-deess`, `--no-gate`, `--no-rnnoise`, `--no-eq`, `--no-warmth`, `--bits 24|16|float`, `--quiet`.

## Build

Butuh Visual Studio 2022 Build Tools (workload C++) dengan CMake dan Ninja — sudah termasuk di dalamnya. Tidak ada dependensi eksternal lain; RNNoise di-vendor di `third_party/`.

```bat
build.bat            :: build 64-bit + 32-bit sekaligus
build.bat x64        :: hanya 64-bit
build.bat x86        :: hanya 32-bit
```

Output (runtime statis, satu file per arsitektur):
- `dist\MicClean.exe` — 64-bit (x64)
- `dist\MicClean-x86.exe` — 32-bit (x86), jalan di Windows 32-bit maupun 64-bit

Verifikasi: `dist\MicClean.exe --selftest` dan `dist\MicClean-x86.exe --selftest`.

## Struktur proyek

```
src/
  main.cpp            Entry point: dispatch CLI / GUI
  app/                engine (thread live), offline, presets, selftest, console
  audio/              WASAPI capture/render (48 kHz mono float)
  dsp/                RNNoise wrapper, spectral denoise (STFT 1024/hop 256),
                      biquad, EQ, de-esser, saturator, gate, compressor + limiter,
                      resampler, filter_chain, spectrum
  io/                 WAV read/write (16/24/32/float, streaming writer)
  ui/                 GUI borderless GDI+ (1220×900)
third_party/rnnoise/  Xiph RNNoise (BSD-3) + model
demo/                 Demo before/after + halaman HTML + screenshot + fb-post.txt
screenshots/          Screenshot PNG (01-live … 06-folder-dialog)
docs/                 Situs showcase untuk GitHub Pages (index.html + assets)
showcase-preview.html Preview satu file (aset tersemat)
dist/                 MicClean.exe (x64) dan MicClean-x86.exe (32-bit) — hasil build
build.bat, CMakeLists.txt
```

## Showcase (GitHub Pages)

Folder `docs/` adalah halaman showcase statis (tanpa dependensi eksternal, semua path relatif) yang dipublikasikan lewat GitHub Pages: **https://joelhkbn.github.io/micclean-studio/**. Isinya: hero, demo before/after dengan pemutar audio + grafik spektrum, daftar fitur, alur DSP, tabel preset, galeri screenshot (klik untuk memperbesar), cara pakai + CLI, dan catatan batasan. Ubah `docs/index.html` lalu push ke `main` untuk memperbarui. `showcase-preview.html` adalah versi satu file dengan aset tersemat untuk dibuka lokal/dibagikan.

## Demo before/after

Folder `demo/` berisi hasil rekaman nyata lewat jalur akustik asli: kalimat TTS diputar melalui speaker laptop, lalu ditangkap mic laptop memakai `--capture-test` dengan preset Studio Vokal dan profil kalibrasi ruangan.

- `before-after.html` — halaman demo mandiri (pemutar audio tersemat, statistik, grafik spektrum, screenshot).
- `before.wav` / `after.wav` — 24-bit / 48 kHz mono, 21,1 detik.

Hasil terukur pada demo:

| Metrik | Sebelum | Sesudah | Perubahan |
|---|---|---|---|
| SNR | 28,1 dB | 43,2 dB | **+15,1 dB** |
| Noise floor | −50,0 dBFS | −67,5 dBFS | **−17,5 dB** |
| RMS pidato | −21,9 dBFS | −24,3 dBFS | −2,4 dB |
| Peak | −3,8 dBFS | −2,8 dBFS | tanpa clipping |

Perubahan spektrum pidato per band: 60–160 Hz **+1,5 dB**, 160–300 Hz −1,5, 300–800 Hz −2,9, 0,8–1,8 kHz −1,8, 1,8–2,8 kHz −5,8, 2,8–3,6 kHz **−11,8**, 3,6–5 kHz **−13,3**, 5–8 kHz **−15,3**, 8–14 kHz −4,7 dB. Low-mid menguat (hangat), wilayah cempreng dan sibilance ditekan jauh lebih dalam.

## Catatan & batasan

- **Tanpa virtual cable.** MicClean tidak membuat mic virtual; audio hanya keluar lewat monitor headphone dan file rekaman (live atau offline).
- **Kalibrasi butuh hening.** Lakukan saat ruangan sunyi (kipas/AC boleh menyala asal konsisten — itu yang diukur). Kalibrasi ulang bila kondisi ruangan berubah.
- **Kualitas akhir tergantung mic fisik.** Mic array laptop tetap punya batas; jarak ideal 15–30 cm dari mulut.
- **Latensi monitor** sekitar 30 ms (jitter buffer) ditambah buffer WASAPI. Underrun hanya terlihat sesaat setelah start.
- **De-esser & EQ bekerja di domain waktu setelah RNNoise**, sehingga pengurangan high-frequency pada 5–8 kHz cukup kuat di preset default; turunkan slider Cempreng/Udara atau `--noise` bila ingin lebih terang.
- **Auto start** menulis nilai `MicClean` di `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` berisi `"<path exe>" --autostart`; mematikan toggle akan menghapusnya. Tidak perlu hak admin.
- **Minimize ke tray** hanya menyembunyikan jendela (proses, mic, monitor, dan rekaman tetap jalan). Tombol **×** benar-benar menutup aplikasi (atau pilih *Keluar* di menu tray).
- **Jendela tidak selalu di atas (always on top).** MicClean adalah jendela borderless biasa; ia bisa berada di belakang jendela lain seperti aplikasi umumnya.
- **Lisensi RNNoise**: BSD-3-Clause, lihat `third_party/rnnoise/COPYING`.
