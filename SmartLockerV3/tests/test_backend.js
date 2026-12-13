const assert = require("assert");
const { computeBase14Prefix, generatePinForAccount, migrateDatabase } = require("../tools/migrate_v2_to_v3");

let passed = 0;
function check(name, fn) {
  fn();
  passed++;
  console.log(`PASS ${String(passed).padStart(2, "0")}: ${name}`);
}

check("Prefix basis 14 sesuai tabel skripsi (Rudy=27D4, Farhan=B564, Hengky=2800)", () => {
  assert.strictEqual(computeBase14Prefix("5395", "20260322"), "27D4");
  assert.strictEqual(computeBase14Prefix("3586", "20260410"), "B564");
  assert.strictEqual(computeBase14Prefix("8624", "20260601"), "2800");
});

check("Generator PIN migrasi menghasilkan 8 karakter basis 14", () => {
  assert.match(generatePinForAccount("akun_01"), /^27D4[0-9A-D]{4}$/);
  assert.match(generatePinForAccount("akun_02"), /^B564[0-9A-D]{4}$/);
  assert.match(generatePinForAccount("akun_03"), /^2800[0-9A-D]{4}$/);
});

check("Migrasi V2 -> V3 menghapus sandi plaintext, lock, kode_masuk, dan menjaga paket aktif", () => {
  const v2 = {
    akun_01: {
      nama: "Ahmad",
      sandi: "Ahmad123",
      keadaan: { paket: 1, fsm: "TERISI_TERKUNCI", loker: "tertutup", lock: 0, kode_masuk: "", kode_random: "4D1C68C2" },
    },
    akun_02: {
      nama: "Bakri",
      sandi: "Bakri123",
      keadaan: { paket: 0, fsm: "KOSONG", loker: "tertutup", lock: 0, kode_masuk: "", kode_random: "" },
    },
  };
  const v3 = migrateDatabase(v2, 9999);
  assert.strictEqual(v3.schema_version, 3);
  assert.strictEqual(v3.akun_01.sandi, undefined);
  assert.strictEqual(v3.akun_01.keadaan.lock, undefined);
  assert.strictEqual(v3.akun_01.keadaan.kode_masuk, undefined);
  assert.strictEqual(v3.akun_01.keadaan.kode_random, "4D1C68C2");
  assert.ok(v3.akun_01.keadaan.active_tx_id.length > 0);
  assert.strictEqual(v3.akun_02.keadaan.kode_random, "");
});

console.log(`\nTotal ${passed} migration tests passed.`);
