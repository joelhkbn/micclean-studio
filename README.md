# MicClean Studio

MicClean Studio adalah aplikasi Windows yang membuat mic bawaan laptop terdengar lebih jernih dan hangat. Aplikasi ini mengurangi noise ruangan, mengatur suara, dan bisa merekam hasilnya ke file WAV.

Untuk siapa: siapa saja yang merekam suara, meeting, atau podcast dari mic laptop. Tidak perlu virtual cable dan tidak perlu install driver.

**Unduh:** [GitHub Releases resmi](https://github.com/joelhkbn/micclean-studio/releases/latest) — pilih `MicClean.exe` (64-bit, Windows 10/11) atau `MicClean-x86.exe` (32-bit). Tidak ada installer; jalankan langsung filenya.

**Contoh hasil dan tampilan:** [joelhkbn.github.io/micclean-studio](https://joelhkbn.github.io/micclean-studio/)

![Tampilan MicClean Studio](demo/screenshot.png)

## Cara pakai

1. Jalankan `MicClean.exe`.
2. Klik **Kalibrasi Ruangan**, lalu diam ±2,5 detik. Mic mengukur suara latar ruangan.
3. Klik **Start**. Indikator berubah menjadi LIVE.
4. Pilih preset **Studio Vokal** (bawaan), **Podcast**, **Noise Berat**, atau **Rekaman Bersih**. Slider juga bisa diubah sendiri.
5. Nyalakan **Monitor** untuk mendengar lewat headphone/speaker, atau klik **Rekam** untuk menyimpan file WAV 24-bit 48 kHz. Tahan tombol **Bypass** untuk membandingkan dengan mic mentah.

## Batas penting

- **Tanpa virtual cable.** MicClean tidak membuat mic virtual. Suara hanya keluar lewat monitor headphone dan file rekaman (langsung atau proses WAV offline).
- Kalibrasi butuh ruangan hening. Kipas/AC boleh menyala asal konsisten; kalibrasi ulang kalau kondisi ruangan berubah.
- Kualitas akhir tetap tergantung mic fisik laptop. Jarak ideal 15–30 cm dari mulut.
- Latensi monitor sekitar 30 ms ditambah buffer WASAPI.
- De-esser dan EQ bekerja setelah RNNoise, jadi suara 5–8 kHz bisa terdengar lebih redup di preset bawaan. Turunkan slider Cempreng/Udara atau `--noise` kalau ingin lebih terang.
- Tombol **×** menutup aplikasi. Tombol **—** hanya menyembunyikan jendela ke tray; proses, mic, monitor, dan rekaman tetap jalan. Jendela tidak selalu di atas (always on top).
- Auto start menulis entri `MicClean` di `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` (tanpa admin); mematikan toggle akan menghapusnya.
- Kalau folder exe tidak bisa ditulis, rekaman disimpan di `%USERPROFILE%\Music\MicClean`.

<details>
<summary>Fitur, preset, rekaman, CLI, build, dan demo</summary>

### Fitur

- Pembersihan noise dua lapis: RNNoise (Xiph) + spectral suppressor yang mengikuti profil noise ruangan hasil kalibrasi.
- Rantai vokal studio: EQ anti-cempreng, de-esser, warmth saturator, noise gate, compressor, limiter −1 dBFS.
- Monitor headphone + rekaman 24-bit WAV (raw dan processed) tanpa virtual cable.
- Tampilan borderless: spectrum analyzer 48 band, meter level & gain reduction, indikator VAD, preset sekali klik, slider per tahap, tombol Bypass.
- System tray & auto start; menu **⋯** untuk pindah folder rekaman, buka folder, mulai otomatis dengan Windows, sembunyikan ke tray, keluar.
- Mode offline: proses file WAV (PCM 8/16/24/32, float 32/64, mono/stereo) ke 24-bit/16-bit/float.
- Self-test numerik DSP: `--selftest` (18 pemeriksaan).

### Preset

| Preset | Cocok untuk | Karakter |
| --- | --- | --- |
| **Studio Vokal** | Default mic laptop | RNNoise 90%, spectral 60%, EQ hangat & anti-cempreng, makeup +6 dB |
| **Podcast** | Ngobrol panjang | Lebih natural, kompresi ringan, makeup +5 dB |
| **Noise Berat** | Kipas/AC/keramaian | RNNoise 96%, spectral 85%, gate lebih agresif, makeup +5 dB |
| **Rekaman Bersih** | Rekaman netral | Gate lembut, makeup +4 dB |

### Rekaman dan pengaturan

- Lokasi default: folder `recordings\` di sebelah `MicClean.exe`; fallback `%USERPROFILE%\Music\MicClean`.
- Nama file: `micclean-YYYYMMDD-HHMMSS.wav` (WAV PCM 24-bit, 48 kHz, mono).
- Pindah folder: **⋯ → Pilih folder rekaman...**; pengaturan di `%APPDATA%\MicClean\settings.ini`, profil kalibrasi di `%APPDATA%\MicClean\calibration.dat`.

### CLI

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

Opsi `--process` lengkap: `--preset studio|podcast|noise|recording`, `--calibration <file>`, `--noise 0..100`, `--spectral 0..100`, `--warmth/--mud/--harsh/--air/--deess/--gate/--comp/--makeup/--input-gain/--output-gain <dB>`, `--deess-ratio <n>`, `--no-comp`, `--no-deess`, `--no-gate`, `--no-rnnoise`, `--no-eq`, `--no-warmth`, `--bits 24|16|float`, `--quiet`.

### Build

Butuh Visual Studio 2022 Build Tools (workload C++) dengan CMake dan Ninja. Tidak ada dependensi eksternal lain; RNNoise di-vendor di `third_party/`.

```bat
build.bat            :: build 64-bit + 32-bit sekaligus
build.bat x64        :: hanya 64-bit
build.bat x86        :: hanya 32-bit
```

Output: `dist\MicClean.exe` (64-bit) dan `dist\MicClean-x86.exe` (32-bit, jalan di Windows 32-bit maupun 64-bit). Verifikasi: `dist\MicClean.exe --selftest` dan `dist\MicClean-x86.exe --selftest`.

### Demo before/after

Folder `demo/` berisi rekaman nyata lewat jalur akustik asli (TTS diputar lewat speaker laptop, ditangkap mic laptop dengan `--capture-test`, preset Studio Vokal + kalibrasi). File: `before-after.html`, `before.wav`, `after.wav` (24-bit/48 kHz mono, 21,1 detik). Hasil terukur: SNR 28,1 → 43,2 dB, noise floor −50,0 → −67,5 dBFS, tanpa clipping.

### Lisensi

RNNoise: BSD-3-Clause, lihat `third_party/rnnoise/COPYING`.

</details>
