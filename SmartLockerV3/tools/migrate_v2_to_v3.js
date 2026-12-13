/**
 * Script Migrasi Database Aman: SmartLocker V2 -> V3 (Client-Side Web + ESP32 PIN Gen)
 * - Menghapus field `sandi` plaintext (diganti Firebase Auth)
 * - Menghapus field legacy `lock` dan `kode_masuk`
 * - Mempertahankan transaksi/paket aktif (`paket == 1`)
 *
 * Penggunaan:
 *   node tools/migrate_v2_to_v3.js <input_v2.json> <output_v3.json>
 */
const crypto = require("crypto");
const fs = require("fs");
const path = require("path");

const ALPHABET = "0123456789ABCD";
const OWNERS = {
  akun_01: { nama: "Rudy", email: "rudi@gmail.com", prefix: "27D4" },
  akun_02: { nama: "Farhan", email: "farhan@gmail.com", prefix: "B564" },
  akun_03: { nama: "Hengky", email: "hengky@gmail.com", prefix: "2800" },
};

function computeBase14Prefix(last4Phone, yyyymmdd) {
  let r = (BigInt(Number(last4Phone)) * BigInt(Number(yyyymmdd))) % 38416n;
  const digits = ["0", "0", "0", "0"];
  for (let i = 3; i >= 0; i--) {
    digits[i] = ALPHABET[Number(r % 14n)];
    r /= 14n;
  }
  return digits.join("");
}

function generatePinForAccount(akun) {
  const owner = OWNERS[akun];
  if (!owner) throw new Error(`Akun tidak dikenal: ${akun}`);
  let suffix = "";
  for (let i = 0; i < 4; i++) suffix += ALPHABET[crypto.randomInt(0, ALPHABET.length)];
  return owner.prefix + suffix;
}

function migrateDatabase(rawDb, nowMs = Date.now()) {
  const out = {
    schema_version: 3,
    riwayat: rawDb.riwayat || {},
  };

  for (const akun of Object.keys(OWNERS)) {
    const src = rawDb[akun] || {};
    const k = src.keadaan || {};
    const paket = Number(k.paket || 0) === 1 ? 1 : 0;
    const loker = k.loker === "terbuka" ? "terbuka" : "tertutup";
    const fsm = paket === 1
      ? (k.fsm === "GANGGUAN" ? "GANGGUAN" : "TERISI_TERKUNCI")
      : "KOSONG";

    let kodeRandom = typeof k.kode_random === "string" ? k.kode_random.toUpperCase() : "";
    let txId = typeof k.active_tx_id === "string" && k.active_tx_id ? k.active_tx_id : "";

    if (paket === 1) {
      if (!/^[0-9A-D]{8}$/.test(kodeRandom)) kodeRandom = generatePinForAccount(akun);
      if (!txId) txId = `tx_${akun}_${nowMs}`;
    } else {
      kodeRandom = "";
      txId = "";
    }

    out[akun] = {
      nama: OWNERS[akun].nama,
      email: src.email && !src.email.includes("gmail.com") ? src.email : OWNERS[akun].email,
      pin_prefix: OWNERS[akun].prefix,
      keadaan: {
        fsm,
        gangguan: Number(k.gangguan || 0) === 1 ? 1 : 0,
        loker,
        paket,
        kode_random: kodeRandom,
        transaction_id: txId,
        active_tx_id: txId,
        version: Number(k.version || 1),
        event_id: Number(k.event_id || 1),
        ack: k.ack || { request_id: 0, result: "MIGRATED", event_id: 0 },
      },
    };
  }
  return out;
}

if (require.main === module) {
  const inPath = process.argv[2];
  const outPath = process.argv[3];
  if (!inPath || !outPath) {
    console.error("Usage: node tools/migrate_v2_to_v3.js <input_v2.json> <output_v3.json>");
    process.exit(1);
  }
  const input = JSON.parse(fs.readFileSync(path.resolve(inPath), "utf8"));
  const migrated = migrateDatabase(input);
  fs.writeFileSync(path.resolve(outPath), JSON.stringify(migrated, null, 2), "utf8");
  console.log(`Migrasi selesai -> ${outPath}`);
}

module.exports = { computeBase14Prefix, generatePinForAccount, migrateDatabase };
