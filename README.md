# N-PSX - emulator PlayStation 1 untuk Nokia N82 / N95 / N95 8GB (S60 3rd Edition FP1)

Emulator PS1 ditulis dari nol: inti emulasi berupa C++ murni (bisa dikompilasi dan diuji di PC), lalu dibungkus aplikasi Symbian C++ (EGL/OpenGL ES 1.1,
menu pustaka game, pemetaan tombol, audio, memory card, screenshot).

## STATUS (jujur)
Terbukti (di PC, dengan BIOS SCPH1001 dan disc milik pengguna yang diuji di lingkungan pengembangan):
- Inti emulasi: CPU R3000A (interpreter + cache blok instruksi, hasilnya identik bit demi bit), GTE, GPU software, DMA, timer, CD-ROM, joypad, memory card,
  SPU (tanpa reverb), MDEC. Seluruh uji unit di `tests/` lulus (`cd tests && make`).
- Twisted Metal 2 (repack): menu -> pilih kendaraan -> balapan. Harvest Moon: Back to Nature (patch Indonesia): judul -> permainan baru -> ladang, dengan audio.
Belum terbukti:
- Bagian Symbian (Main/AppUi/GlView/Core/PsxAudio/KeyDefaults dst.) BELUM PERNAH dikompilasi atau dijalankan di ponsel. Nama konstanta SDK, UID, dan perilaku audio/EGL perlu diperiksa.
- Kecepatan di ponsel 332 MHz tanpa JIT (kemungkinan jauh di bawah kecepatan penuh untuk game 3D). Dynarec ARM belum ada.
- MDEC (video FMV) hanya diuji terhadap IDCT floating point, belum dengan FMV sungguhan. Audio XA-ADPCM dari CD belum ada. Reverb SPU belum ada.

## Fitur aplikasi
- Menu dengan wallpaper bergerak/bisa diganti, pustaka game (daftar atau grid 2x2/2x3/3x3/3x4) dengan cover box art dan info game
- Orientasi: Portrait / Landscape / Landscape Flip / Auto (sensor; hanya N95 & N95 8GB)
- Pemetaan tombol keypad -> tombol PS1 yang bisa diubah (keymap.ini), rotasi D-pad
- Save/Load state lengkap (CPU, GPU, SPU, CD-ROM, timer, DMA, MDEC), cheat (.cht), memory card (.mcr), bahasa Inggris/Indonesia, kirim log (Bluetooth/e-mail), pemilihan drive/folder BIOS dan game
- Multiplayer Wi-Fi (TCP, lockstep) dan Bluetooth (kerangka)
- Mode CPU (menu utama -> "Mode CPU"): **Interpreter** (murni, paling sederhana) atau **Cache blok (cepat)** (bawaan; hasil identik, ~1,5x lebih cepat di PC).
  Pilihan disimpan di NPSX.ini (token ke-10) dan boleh diganti kapan saja, termasuk saat game berjalan (terbukti aman: hash keadaan identik walau mode diganti berkali-kali).
  "Dynarec ARM" belum ada: nilai ECpuDynarec dicadangkan di kode (Psx.h) untuk nanti, dan sementara memakai cache blok. Opsi di menu sengaja diberi nama jujur, bukan "Dynarec".
- Screenshot: tekan tombol 0 (bisa diubah di menu Pemetaan tombol, baris SHOT) atau menu "Ambil screenshot". Disimpan sebagai PNG 8-bit RGB pada resolusi asli game
  di <drive>:\PSX\screenshots\<game>_0001.png, _0002.png, ... Pesan konfirmasi tampil di bawah layar. Penulis PNG (src/Screenshot.cpp) tanpa pustaka luar,
  diuji terhadap dekoder independen (Pillow): CRC, Adler-32, dan piksel cocok.

## Berkas yang TIDAK disertakan (pasang manual)
- BIOS PS1: salin scph1001.bin (512 KB, BIOS NTSC-U) ke <drive>:\PSX\bios\
- Game: letakkan .cue+.bin / .iso / .img di <drive>:\PSX\games\
- Menu "Penyimpanan (drive)" memutar drive C/E/F; folder BIOS dan game juga bisa diubah lewat C:\Data\NPSX.ini

## Struktur proyek
- inc/, src/        : kode sumber. Inti murni (tanpa Symbian): R3000(+Blocks), Gte, Gpu, Cdrom, Spu, Mdec, MemCard, PsxBus, InputMap, Screenshot.
                      Bagian Symbian: Main, AppUi, GlView, GlText, Core, Library, CoverLoader, PsxAudio, KeyDefaults, I18n, Config, Logger, SaveState, Cheats, Netplay, Orientation.
- group/            : NPSX.mmp, NPSX.pkg, bld.inf (S60 3rd FP1; perlu SDK + plugin OpenGL ES dan Sensor API)
- data/, icon/, lang/ : resource (.rss), ikon SVG (konversi ke .mif dengan mifconv), terjemahan menu
- tests/            : uji unit PC (`make`), benchmark, alat uji dengan disc (play_test), perekam video (record_test)

## Cara membangun
- Symbian: S60 3rd FP1 SDK + plugin OpenGL ES 1.1 + Sensor API; `bldmake bldfiles && abld build gcce urel && makesis NPSX.pkg` (atau toolchain Epoc.cmake). Cocokkan UID/capability dengan sertifikat Anda.
- PC (uji): `cd tests && make` (butuh g++). Contoh uji dengan BIOS dan disc: lihat bagian "Uji dengan disc" di bawah.

## Lokasi file (bisa diganti)
Bawaan: <drive>:\PSX\  (E: jika ada, kalau tidak C:)
  bios\scph1001.bin   games\*.cue|bin|iso|img   wallpapers\  covers\  states\  cheats\  lang\  log.txt
- Menu "Storage (drive)" memutar drive C -> E -> F ... dan membuat ulang folder di drive itu.
- Folder BIOS dan games juga bisa diarahkan manual lewat C:\Data\NPSX.ini, token ke-7 dan ke-8
  (path lengkap tanpa spasi, "-" = bawaan). Contoh isi file:
  3 0 en 2 7777 E E:\ISO\ E:\Games\PS1\
  Format: orient wallpaper lang frameskip port drive biosdir gamedir

## Tampilan pustaka game
- Mode: Daftar (cover di kiri, info di kanan), Grid 2x2, 2x3, 3x3, 3x4 (kolom x baris saat potret; di landscape dibalik)
- Info game: nama, format (CUE/BIN/ISO/IMG), ukuran, tanggal berkas, jumlah save state
- Tombol di pustaka: panah = pilih, OK = main, * = ganti mode tampilan, # = ganti varian cover, soft kanan = kembali
- Cover: covers\<nama game>.jpg/.png; varian lain: <nama game>_2.jpg, _3.jpg ... (dipilih dengan #, tersimpan di <nama>.cov)
- Mode terakhir disimpan di NPSX.ini (token ke-9)

## CPU R3000A (src/R3000.cpp)
Interpreter MIPS-I lengkap: delay slot branch & load, eksepsi (syscall, break, overflow, alignment, interrupt), COP0 (SR/CAUSE/EPC/RFE),
MULT/DIV (termasuk kasus bagi nol), LWL/LWR/SWL/SWR, cache terisolasi, scratchpad, mirror RAM, register I/O dasar (I_STAT/I_MASK, GPUSTAT).
Kode C++ murni, jadi bisa diuji di PC:
  cd tests && g++ -O2 -I../inc test_r3000.cpp ../src/R3000.cpp -o test_r3000 && ./test_r3000
Anggaran instruksi per frame ada di Core.cpp (KInstrPerFrame = 120000; PS1 asli sekitar 560.000).

## GPU & bus (src/Gpu.cpp, src/PsxBus.cpp)
- GPU: perintah GP0/GP1, poligon flat/gouraud/bertekstur (4/8/15-bit, CLUT, texture window), segi empat, garis & polyline, rect 1x1/8x8/16x16/bebas,
  fill, transfer CPU<->VRAM dan VRAM->VRAM, semi-transparan (4 mode), mask bit, draw area/offset, mode tampil 256/320/368/512/640 x 240/480, 24-bit.
  Belum: dithering, penyaringan interlace, timing GPU sebenarnya.
- Bus: DMA kanal 2 (GPU: linked list & blok) dan kanal 6 (OTC), DPCR/DICR + IRQ3, timer dasar, SPUSTAT, stub CD-ROM/joypad.
Uji di PC:
  cd tests && make

## Yang masih TODO (jujur)
- Reverb/noise/modulasi pitch SPU, audio CD/XA, memory card, MDEC (video FMV), dynarec ARM
- Boot dari disc game belum pernah diuji (hanya BIOS tanpa disc dan uji sintetis)
- Kecepatan: interpreter ~60 juta instruksi/detik di PC; PS1 butuh ~34 juta/detik, jadi di Nokia 332 MHz tanpa dynarec akan jauh di bawah kecepatan penuh

## MDEC / video FMV (src/Mdec.cpp)
Dekoder makroblok: aliran run/level (halfword: 6 bit run + 10 bit level, EOB 0xFE00, DC = 6 bit skala + 10 bit), dekuantisasi `(level*qscale*Q+4)/8`, zigzag,
IDCT 2D dengan matriks skala (perintah 3), YUV->RGB, keluaran 15-bit (+bit15), 24-bit, atau monokrom 4/8-bit, bertanda/tak bertanda. Perintah 1 (decode),
2 (tabel kuantisasi), 3 (tabel skala), register 0x1F801820/24, DMA kanal 0 (RAM->MDEC) dan kanal 1 (MDEC->RAM, boleh dimulai lebih dulu dan menunggu data).
Dekode VLC dilakukan game sendiri di CPU, jadi tidak perlu ada di emulator.
- Diuji (tests/test_mdec.cpp): 60 makroblok acak dibanding IDCT floating point (selisih terbesar 2 dari 255), warna, format 15/24-bit, bit status, DMA kanal 1 menunggu kanal 0.
- BELUM TERBUKTI pada FMV sungguhan: disc yang tersedia (Twisted Metal 2 repack, Harvest Moon) tidak memakai MDEC. Asumsi yang belum terverifikasi terhadap perangkat keras:
  tabel kuantisasi dipakai dalam urutan raster (indeks = posisi zigzag dipetakan ke raster), pembulatan IDCT/konversi warna, pewaktuan. Jika video terlihat salah warna/blok, periksa asumsi ini dulu.
- Belum ada: audio XA-ADPCM dari CD-ROM (berkas .XA seperti folder STR di Harvest Moon), jadi musik/suara yang berasal dari XA tidak terdengar.

## Uji dengan game nyata (di PC) dan bug yang ditemukan
- Twisted Metal 2 (repack tanpa video/audio CD): judul -> menu -> pilih kendaraan -> balapan sungguhan.
- Harvest Moon: Back to Nature (patch Indonesia v2, SLUS-011.15): logo -> layar judul -> permainan baru -> ladang (jalan, mencangkul, jam bergerak 6:00 -> 7:50), dengan audio dari SPU.
  FMV (MDEC) belum diemulasi; video intro/ending kemungkinan tidak tampil.
- Bug emulator yang ditemukan lewat Harvest Moon dan sudah diperbaiki:
  1. Penulisan BFRD (CD-ROM) memutar ulang buffer ke awal. Game membaca sektor dua tahap (12 byte header lewat DMA, lalu 2048 byte data); BFRD kedua harus MELANJUTKAN bila FIFO belum habis.
  2. JOY_STAT bit 7 (level /ACK) ditahan menyala sampai flag IRQ di-ack, sehingga rutinitas pad BIOS yang menunggu bit itu turun macet selamanya. Sekarang denyut singkat (~300 siklus), terpisah dari flag IRQ (bit 9).
- Merekam video + audio (demonstrasi): tests/record_test.cpp (lihat komentar di berkasnya); contoh encode: ffmpeg -f rawvideo -pixel_format rgb24 -video_size 320x240 -framerate 30.24 -i video.rgb -i audio.wav ...
- Penelusuran perintah CD saat debugging: kompilasi dengan -DNPSX_CD_TRACE (play_test, NPSX_CD_TRACE_AT=<frame>).

## Cache blok instruksi (src/R3000Blocks.cpp) -- langkah menuju dynarec
Instruksi dikelompokkan menjadi blok terdekode (maks 64 instruksi, berakhir di cabang + delay slot, tidak melintasi halaman 4 KB) dan dijalankan tanpa
fetch/decode/pengecekan alignment/pengecekan interrupt per instruksi. Instruksi rumit (SYSCALL, BREAK, MTC0, RFE, cabang di delay slot) tetap dijalankan
interpreter satu per satu agar semantik persis. RAM yang berubah (CPU, DMA CD/GPU/SPU/OTC, cheat, memuat state) membuang blok halaman itu.
- Mode: CR3000::SetBlockMode(aktif, exact). exact = tidak pernah melampaui jumlah instruksi yang diminta (dipakai untuk membandingkan dengan interpreter);
  CPsxBus memakai mode cepat (boleh melampaui sampai satu blok per irisan).
- BUKTI KEBENARAN (di PC): hash RAM + register + VRAM IDENTIK antara interpreter lama dan cache blok mode exact pada boot BIOS 300 frame dan pada Twisted Metal 2 selama 3600 frame
  (GTE, DMA, kode dimuat dari disc, eksepsi, interrupt). Uji acak tests/test_blocks.cpp: 600 program acak (18 juta instruksi, termasuk kode menimpa dirinya sendiri,
  eksepsi, interrupt, delay slot aneh, nilai batas) + 3 uji deterministik; 15 bug sengaja disuntikkan (uji mutasi) dan SEMUANYA tertangkap.
- Kecepatan (PC, bukan ponsel): boot BIOS ~79 -> ~110 (exact) / ~115 (cepat) juta instruksi/detik; Twisted Metal 2 ~151 -> ~235 / ~253 juta instruksi/detik (+56..68%).
- Mode cepat tidak bit-identik dengan interpreter (waktu perangkat maju per blok, bukan per 256 instruksi) tetapi game tetap berjalan normal.
- DYNAREC ARM BELUM ADA: tidak ada kompiler/emulator ARM di lingkungan pengembangan ini, jadi kode mesin ARM tidak bisa diuji sama sekali di sini. Struktur blok ini adalah
  dasar yang diperlukan: pemancar kode ARM tinggal menerjemahkan TOp per blok ke instruksi ARM (RChunk::CreateLocalCode di Symbian; izin dan perilaku cache instruksi
  S60 perlu dicek di perangkat). Sebaiknya dikerjakan bersama pengujian langsung di ponsel.

## Optimasi kecepatan (hasil ukur di PC pengembangan, bukan di ponsel)
Beban uji: boot BIOS 300 frame (168 juta instruksi, termasuk GPU), tests/bench.cpp.
- Sebelum: sekitar 36 juta instruksi/detik. Sesudah: sekitar 65 juta instruksi/detik (+80%).
- Interpreter CPU: jalur cepat akses RAM (tanpa panggilan fungsi), pengecekan interrupt hanya saat SR/CAUSE/I_STAT/I_MASK berubah, fetch langsung dari RAM.
  Hash keadaan CPU identik dengan versi lama pada tahap ini (perilaku tidak berubah).
- Rasterizer segitiga: edge function bertahap 32-bit, rentang x per baris dihitung langsung (tidak menguji piksel di luar segitiga),
  warna/UV dengan gradien 16.16 (tanpa pembagian 64-bit per piksel). Segitiga flat identik piksel demi piksel dengan versi lama (2000 segitiga acak);
  gouraud berbeda maks 1/31 pada ~0,03% piksel; bertekstur berbeda pada ~0,15% piksel (pembulatan UV di batas texel).
  Menu BIOS: 0,09% piksel berbeda. Selisih ini menggeser hash CPU karena BIOS membaca balik VRAM.
- Presentasi: konversi layar + unggah tekstur hanya tiap (frameskip+1) langkah (Config iFrameSkip, bawaan 2). Emulasi tetap berjalan penuh.
- Perkiraan jujur untuk Nokia 332 MHz tanpa JIT: kemungkinan hanya beberapa juta instruksi/detik (PS1 butuh ~34 juta). Angka PC di atas TIDAK bisa dipindahkan langsung.
Catatan: setelah root counter + SIO bertimer, BIOS berjalan lebih jauh (menu beranimasi, pad & kartu dibaca), jadi beban benchmark berubah dan angkanya (~90 juta instruksi/detik) tidak bisa dibandingkan langsung dengan angka di atas.
Alat: tests/bench.cpp (benchmark + hash determinisme).  Langkah berikutnya yang paling berpengaruh: dynarec/blok cache ARM, frameskip adaptif.

## Pemetaan tombol (src/InputMap.cpp, src/KeyDefaults.cpp)
Layout bawaan (keypad N95 / N82, slider tertutup):
| Ponsel | Tombol PS1 |
| D-pad atas/bawah/kiri/kanan | Atas / Bawah / Kiri / Kanan |
| Tengah D-pad, 8, 5 | Silang |
| 2 / 4 / 6 | Segitiga / Kotak / Lingkaran |
| 1 / 3 | L1 / R1 |
| 7 / 9 | L2 / R2 |
| * | Select |
| # atau Kirim | Start |
| Soft kiri / soft kanan | kembali ke menu emulator |
- Menu utama -> "Pemetaan tombol": pilih tombol PS1, tekan OK, lalu tekan tombol ponsel yang diinginkan (soft kanan = batal). Baris "Kembalikan bawaan" dan "Rotasi D-pad" (0/90/180/270; memutar arah dan tombol wajah searah jarum jam, berguna di landscape).
- Disimpan di <drive>:\PSX\keymap.ini, baris "KODE=NAMA" (mis. 52=SQUARE) dan "ROT=n". Bisa diedit manual; nama: UP DOWN LEFT RIGHT CROSS CIRCLE SQUARE TRIANGLE L1 L2 R1 R2 START SELECT MENU.
- Beberapa tombol bisa menuju satu tombol PS1; satu tombol ponsel hanya satu fungsi. Tombol tertahan dilepas otomatis saat aplikasi kehilangan fokus.
- Catatan: banyak keypad ponsel hanya mampu mendeteksi 2 tombol bersamaan (hantu matriks); kombinasi 3 tombol mungkin tidak terbaca. Hanya pad digital (tanpa analog, L3/R3). Tombol media slider N95 belum dipetakan.
- Nama konstanta EStdKeyNkpAsterisk dan EStdKeyHash di KeyDefaults.cpp perlu dicocokkan dengan SDK S60 Anda.
Uji logika di PC: cd tests && make (termasuk test_input).

## Save / Load state (StateIO.h, SaveState.cpp, Core.cpp)
Format v3: "PSXS" + versi + bagian bersekat (tag 4 byte + panjang + data): CPU (+cop0, GTE, scratchpad, register I/O, jumlah instruksi), bus (joypad/SIO, timer, DMA MDEC yang menunggu),
CD-ROM, SPU (register, voice, RAM suara 512 KB), MDEC (+isi FIFO), RAM utama 2 MB, GPU (seluruh keadaan internal) + VRAM 1 MB, waktu VBLANK. Ukuran ~3,5 MB.
TIDAK ikut: disc yang terpasang (harus disc yang sama), isi memory card (.mcr tetap berkas terpisah), buffer audio keluaran (dikosongkan saat memuat).
Pemuatan memeriksa SEMUA bagian dulu (ada dan ukurannya cocok); state rusak/terpotong/format lama ditolak tanpa mengubah mesin. Memuat membuang cache blok. State dari build lain
(ukuran struktur berbeda) ditolak. Menu "Simpan state"/"Muat state" menampilkan pesan hasil di bawah layar.
- Bukti (di PC): tests/test_state.cpp - round-trip pada 12 beban kerja acak (CPU menjalankan kode nyata + GPU, SPU, timer, joypad, MDEC, CD-ROM, DMA) dengan mesin penerima yang
  berriwayat LAIN, ditambah uji khusus (DMA MDEC menunggu, alamat transfer SPU, cache blok). 18 bug sengaja (bagian yang lupa dipulihkan) disuntikkan dan semuanya tertangkap.
  tests/state_roundtrip.cpp dengan game nyata: Harvest Moon (disimpan saat bermain) dan Twisted Metal 2 (saat balapan): 500 frame sesudah muat identik bit demi bit dengan yang tidak dimuat
  (RAM, VRAM, register CPU, sampel audio). Contoh: ./state_roundtrip BIOS.bin disc.bin 4800 500 "skrip tombol"

## Memory card (src/MemCard.cpp)
Kartu 128 KB (1024 sektor x 128 byte) di port 1 (slot 2 aktif bila ada berkasnya). Protokol SIO0: baca ('R'), tulis ('W', dengan cek checksum: status 47h/4Eh/FFh),
Get ID ('S'), FLAG kartu-baru, sektor di luar batas. Format awal: header "MC", 15 blok direktori bebas, daftar sektor rusak, salinan header di sektor 63.
Berkas: <drive>:\PSX\memcard1.mcr dan memcard2.mcr (gambar mentah 131.072 byte, kompatibel dengan emulator lain). Disimpan otomatis ~20 langkah setelah tulis terakhir dan saat keluar.
Dengan BIOS asli di PC: layar MEMORY CARD terbuka (CARD1/CARD2/COPY/DELETE) dan kartu dianggap valid. Belum diuji: menyimpan game sungguhan, COPY/DELETE, format kartu dari BIOS.

## Temuan penting saat uji dengan BIOS & game (sudah diperbaiki)
- Root counter (timer 0-2) kini memicu IRQ4-6; tanpa itu menu BIOS tidak beranimasi.
- SIO0: byte butuh waktu (8 x BAUD siklus) dan ACK (IRQ7, STAT bit7/9) datang SESUDAH byte selesai; BIOS menghapus flag IRQ7 dulu lalu mengecek. Tanpa ini BIOS menganggap pad tidak ada.
- Perintah CD "Play" (audio) dijawab tanpa suara.

## SPU / suara (src/Spu.cpp, src/PsxAudio.cpp)
24 voice: dekoder ADPCM (5 filter, loop start/end/repeat), envelope ADSR (linear & eksponensial), volume per voice + utama, pitch (interpolasi linear),
key on/off, ENDX, RAM suara 512 KB, transfer manual (FIFO) dan DMA kanal 4, IRQ alamat SPU (IRQ9), SPUCNT/SPUSTAT, buffer keluaran 44,1 kHz stereo.
Belum ada: reverb, modulasi pitch, noise, audio CD/XA, sweep volume (didekati sebagai volume tetap), interpolasi Gaussian asli.
PsxAudio.cpp memutar lewat CMdaAudioOutputStream (belum diuji di perangkat). Jika emulasi lebih lambat dari waktu nyata, suara akan terputus-putus.
Uji di PC dengan BIOS asli menghasilkan nada startup ~3,7 detik berfrekuensi harmonis (32/65/100/132/264 Hz); isinya belum didengarkan manusia.

## GTE (src/Gte.cpp)
Semua 22 perintah: RTPS, RTPT, NCLIP, OP, MVMVA (termasuk bug far-color & matriks "sampah"), DPCS/DPCT, INTPL, DCPL, NCS/NCT, NCCS/NCCT,
NCDS/NCDT, CC, CDP, SQR, AVSZ3/4, GPF, GPL. Aritmetika MAC 44-bit dengan flag overflow, saturasi IR/warna/SXY/SZ/OTZ, FIFO SXY/SZ/warna,
pembagian perspektif Newton-Raphson (tabel UNR dihitung dari rumus), LZCR, IRGB/ORGB. Instruksi COP2 memeriksa SR.CU2.
Catatan jujur: nilai harapan di tests/test_gte.cpp diturunkan dari spesifikasi (psx-spx), belum dibandingkan dengan perangkat keras atau emulator
lain; selisih kecil (pembulatan, urutan flag) masih mungkin. Belum ada: perkiraan siklus GTE.
Uji: cd tests && make

## Uji dengan disc (PC)
cd tests && g++ -O2 -I../inc play_test.cpp ../src/R3000.cpp ../src/Gte.cpp ../src/Gpu.cpp ../src/Cdrom.cpp ../src/Spu.cpp ../src/PsxBus.cpp -o play_test
./play_test BIOS.bin disc.bin [frame] [interval] [awalan] ["frame:maskHex:lama,..."]   -> tangkapan layar berkala + statistik perintah CD
Mask tombol: 0x0008 Start, 0x4000 Silang, 0x2000 Lingkaran, 0x1000 Segitiga, 0x8000 Kotak, 0x0010 Atas, 0x0040 Bawah, 0x0080 Kiri, 0x0020 Kanan.
Catatan: perintah CD "Play" (audio CD) dijawab tanpa suara; jika trek audio tidak ada di citra disc, game menganggap lagu langsung selesai.

## CD-ROM & joypad
- CD-ROM (src/Cdrom.cpp): register 0x1F801800-03, FIFO parameter/respons, GetStat, Setloc, ReadN/ReadS, Pause, Stop, Init, Setmode, GetID,
  GetTN/GetTD, Seek, Test, interrupt INT1..INT5 yang menunggu ack, DMA kanal 3. Citra: .cue+.bin (2352), .iso (2048), .img.
  Wilayah disc dilaporkan "SCEA" (CCdrom::SetRegion untuk SCEE/SCEI). Audio CD belum diputar.
- Joypad (SIO0): pad digital di slot 1; slot 2 dan kartu memori = tidak ada perangkat.

## BIOS
BIOS TIDAK disertakan dan harus dipasang manual: salin scph1001.bin (512 KB) ke <drive>:\PSX\bios\.
Uji boot di PC (opsional): cd tests && make boot BIOS=/path/scph1001.bin   (menulis layar.ppm dan audio.wav)
- Sensor API nyata (Orientation.cpp), Bluetooth netplay, submenu bahasa/multiplayer
- Cocokkan UID, header SDK, dan kapabilitas dengan sertifikat/Open Signed Anda

## Optimasi kecepatan (v-speed)
- Temuan dari log perangkat: satu langkah emulasi memakan ~70 ms (bukan 33 ms) karena konversi + `glTexImage2D` layar dilakukan SETIAP langkah (~40 ms di N95), padahal game baru mengganti layar tiap beberapa langkah.
- Layar hanya dikonversi/diunggah bila ada gambar/transfer yang menyentuh area tampil (Gpu.cpp: TakeDirty), unggah memakai `glTexSubImage2D` hanya w x h piksel, Convert 2 piksel sekaligus.
- Loop CPU berbasis waktu nyata (30 ms per langkah), bukan anggaran instruksi adaptif; VBLANK dipicu per ~4096 instruksi.
- Loop tunggu (busy-wait, mis. VSync) dideteksi dan sisa irisan dilewati (R3000Blocks.cpp: IdleCheck) tanpa mengubah hasil.
- Read-ahead 32 KB untuk pembacaan disc beruntun.
- Log kini memuat rincian: SPEED / CPU / GPU+CD / TAMPIL tiap 150 langkah.
- Uji: `tests/test_speed.cpp`.

## Dynarec ARM (eksperimental)
- Menu "Mode CPU" kini bergilir: Interpreter -> Cache blok -> Dynarec ARM. Bawaan tetap Cache blok; Dynarec hanya aktif bila dipilih.
- `R3000Dynarec.cpp` menerjemahkan blok yang sudah didekode (tanpa COP2/GTE, LWL/LWR/SWL/SWR, MFC0) menjadi kode ARM, dikompilasi pada eksekusi ke-2 sebuah blok. Blok lain tetap lewat `ExecBlock`.
- Kode ditulis ke `RChunk::CreateLocalCode` (1 MB); bila gagal dibuat, otomatis kembali ke Cache blok (lihat log "DYNAREC: chunk kode err=...").
- Uji: `tests/test_dynarec.cpp` menjalankan kode ARM hasil dynarec di emulator ARM mini dan membandingkan seluruh keadaan CPU+RAM dengan Cache blok (ribuan program acak).
- Log: baris CPU memuat `native=N%` (persentase instruksi yang berjalan lewat kode native).
