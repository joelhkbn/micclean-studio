# MicClean Studio — showcase site

Halaman statis siap GitHub Pages untuk **MicClean Studio**.

## Status

- Repo: https://github.com/joelhkbn/micclean-studio
- URL: https://joelhkbn.github.io/micclean-studio/
- GitHub Pages: sumber `main` branch, folder `/docs` (file ini + `index.html` + `assets/`).

## Update

Edit `docs/index.html` (semua path relatif ke `assets/`), commit, push ke `main`. Pages build otomatis dalam ~1 menit.

## Isi folder

- `index.html` — halaman showcase (CSS + JS inline, tanpa dependensi eksternal).
- `assets/` — screenshot (`01-live.png` … `06-folder-dialog.png`), audio demo (`before.mp3`, `after.mp3`), `og-cover.jpg`, `favicon.svg`.
- `.nojekyll` — supaya aset dilayani apa adanya.

Halaman ini juga bisa dipakai sebagai subfolder di repo `<user>.github.io` (mis. `/micclean/`) karena semua path relatif.
