# SmartLocker V3 — Sistem Loker Penerimaan Paket 24/7 (Fika Kos)

Arsitektur **SmartLocker V3** yang sepenuhnya mendukung **Web Client-Side (Gratis / Spark Plan Firebase, tanpa perlu Cloud Functions)** dengan pembangkitan PIN dinamis 8 karakter basis 14 berbasis Hardware TRNG (`esp_random()`) pada **ESP32 (`UID_ESP32`)**.

---

## 1. Struktur Folder

```text
SmartLockerV3/
├── README.md
├── firmware/SmartLockerV3/
│   ├── SmartLockerV3.ino      # Entry point sketch Arduino
│   ├── AppMain.h / .cpp       # Inisialisasi sistem, WDT, & loop utama
│   ├── Config.h               # Pemetaan GPIO, kalibrasi sensor, akun & prefix PIN
│   ├── Secrets.example.h      # Template kredensial (salin ke Secrets.h)
│   ├── Secrets.h              # Kredensial lokal perangkat (jangan dipublikasikan)
│   ├── TrustRoots.h           # Sertifikat Google Trust Services Root CA (R1-R4)
│   ├── LockerCore.h           # Logika murni C++11: FSM, PIN basis 14, generator PIN, Filter
│   ├── SharedState.h / .cpp   # Static FreeRTOS queues & snapshot thread-safe
│   ├── StorageService.h/.cpp  # NVS persisten (transaksi aktif, activePin, lockout, eventSeq)
│   ├── FirebaseAuth.h / .cpp  # signInWithPassword + refresh token + retry 401
│   ├── NetworkService.h/.cpp  # Core 0: sync RTDB change-driven, riwayat, backoff, SNTP
│   ├── SensorService.h / .cpp # MC-38, HC-SR04 (TRIG 26 + hysteresis), MPU6050
│   ├── KeypadUiService.h/.cpp # Keypad 4x4 & LCD 16x2 ramah pengguna
│   └── Diagnostics.h / .cpp   # Pemantauan heap, min heap, largest block, & stack
├── firebase/
│   ├── database.rules.json                # Security Rules berbasis UID (least privilege)
│   ├── database.migration.v2_to_v3.json   # Contoh database V3 hasil migrasi
│   └── firebase.json                      # Hosting statis web + database rules (Spark Plan OK)
├── web/                       # 100% Client-Side Static Web (Firebase Hosting / Vercel / GitHub Pages)
│   ├── index.html
│   ├── app.js                 # Firebase Auth + read-only listener RTDB sesuai UID
│   ├── styles.css
│   ├── firebase-config.js     # Isi API key & UID penghuni
│   └── firebase-config.example.js
├── tools/
│   └── migrate_v2_to_v3.js    # Script migrasi aman database V2 -> V3
└── tests/
    ├── test_core.cpp          # Unit test logika inti C++11
    ├── test_backend.js        # Unit test migrasi & rumus basis 14
    └── test_rules.js          # Uji Security Rules dengan Firebase Emulator Suite
```

---

## 2. Mengapa 100% Client-Side Web Tetap Aman?
1. **Pembangkitan PIN oleh Perangkat Tepercaya (ESP32 + Hardware TRNG):**
   Saat paket masuk (`PENERIMAAN -> TERISI_TERKUNCI`), ESP32 membangkitkan PIN 8 karakter (`prefix 4 char + 4 char acak esp_random()`) memakai *rejection sampling*, menyimpannya di NVS (`activePin`), dan mengirimnya ke Firebase (`kode_random`).
2. **Penghuni Read-Only di Web:**
   Sesuai `firebase/database.rules.json`, penghuni (`UID_RUDY`, `UID_FARHAN`, `UID_HENGKY`) hanya boleh **membaca** akun miliknya sendiri dan **dilarang menulis** `kode_random`, `paket`, `fsm`, maupun `riwayat`.
3. **Tanpa Server Node.js / Cloud Functions:**
   Folder `web/` berisi file statis murni (HTML/CSS/JS) sehingga bisa langsung di-host gratis di **Firebase Hosting (Spark Plan)**, **GitHub Pages**, **Vercel**, atau **Netlify**.

---

## 3. Panduan Instalasi Cepat

### A. Firebase Authentication & Hosting (Gratis / Spark Plan)
1. Di Firebase Console -> **Authentication -> Sign-in method**, aktifkan **Email/Password**.
2. Masuk ke tab **Users -> Add user**, lalu buat **4 akun** berikut:

| Pengguna | Node Loker | Email | Kata Sandi (buat di Firebase Auth) | Dipakai Di Mana |
|---|---|---|---|---|
| **Rudy** | `akun_01` (ATAS) | `rudi@gmail.com` | `rudi123` | Login Web + salin UID ke `UID_RUDY` |
| **Farhan** | `akun_02` (TENGAH) | `farhan@gmail.com` | `farhan123` | Login Web + salin UID ke `UID_FARHAN` |
| **Hengky** | `akun_03` (BAWAH) | `hengky@gmail.com` | `hengki123` | Login Web + salin UID ke `UID_HENGKY` |
| **Perangkat ESP32** | Semua (`keadaan`) | `esp32@gmail.com` | *(buat sandi min 6 char)* | Isi email & sandi di `Secrets.h` + salin UID ke `UID_ESP32` |

*(Pastikan email yang dibuat di Firebase Console persis sama dengan yang dipakai saat login di Web — misal jika memakai `hngky@gmail.com`, buat user dengan email tersebut di Firebase Auth).*

3. Salin masing-masing **User UID** dari Firebase Authentication ke:
   - `firebase/database.rules.json` (`UID_RUDY`, `UID_FARHAN`, `UID_HENGKY`, `UID_ESP32`)
   - `web/firebase-config.js` (beserta `apiKey` Web SDK dari Project Settings Firebase)
3. Deploy Security Rules & Web Hosting statis:
   ```bash
   cd firebase
   firebase deploy --only database,hosting
   ```
   *(Atau upload langsung folder `web/` ke GitHub Pages / Netlify / Vercel).*

### B. Firmware ESP32
1. Isi `firmware/SmartLockerV3/Secrets.h` (`WIFI_SSID`, `WIFI_PASSWORD`, `FIREBASE_API_KEY`, `ESP32_AUTH_EMAIL`, `ESP32_AUTH_PASS`).
2. Buka `firmware/SmartLockerV3/SmartLockerV3.ino` di Arduino IDE (`ESP32 Dev Module`, library `ArduinoJson` 7.x & `LiquidCrystal_I2C`), lalu upload.

---

## 4. Verifikasi Kompilasi & Pengujian

Jalankan ulang dari folder `SmartLockerV3`:
- **Unit test C++11:** `g++ -std=c++11 -Wall -Wextra -Werror -pedantic tests/test_core.cpp -o tests/test_core.exe && tests/test_core.exe`
- **Unit test migrasi:** `node tests/test_backend.js`
- **Security Rules Emulator:** `firebase emulators:exec --only database "node tests/test_rules.js"`
- **Kompilasi ESP32:** `arduino-cli compile --fqbn esp32:esp32:esp32 firmware/SmartLockerV3`
