/**
 * Pengujian Security Rules dengan Firebase Emulator Suite.
 * Prasyarat:
 *   npm install --save-dev @firebase/rules-unit-testing
 *   firebase emulators:exec --only database "node tests/test_rules.js"
 */
const fs = require("fs");
const path = require("path");
const { initializeTestEnvironment, assertFails, assertSucceeds } = require("@firebase/rules-unit-testing");

async function main() {
  const rules = fs.readFileSync(path.resolve(__dirname, "../firebase/database.rules.json"), "utf8");
  const testEnv = await initializeTestEnvironment({
    projectId: "azkafirebase-edi3",
    database: { rules, host: "127.0.0.1", port: 9000 },
  });

  await testEnv.withSecurityRulesDisabled(async (ctx) => {
    await ctx.database().ref("/").set({
      akun_01: {
        keadaan: { kode_random: "27D4A1C8", transaction_id: "tx_1", paket: 1, loker: "tertutup", fsm: "TERISI_TERKUNCI", gangguan: 0 },
      },
      akun_02: {
        keadaan: { kode_random: "B5641122", transaction_id: "tx_2", paket: 1, loker: "tertutup", fsm: "TERISI_TERKUNCI", gangguan: 0 },
      },
    });
  });

  const unauth = testEnv.unauthenticatedContext().database();
  const rudy   = testEnv.authenticatedContext("82UlbShPhtY8tjtvcs6n0RPlVoo2").database();
  const esp32  = testEnv.authenticatedContext("gFcVgEPGQaXEaOU7MV8cQjWOm3I3").database();

  // 1. Tolak akses tanpa autentikasi
  await assertFails(unauth.ref("/akun_01").get());

  // 2. Isolasi lintas akun: Rudy bisa baca akun_01, ditolak baca akun_02
  await assertSucceeds(rudy.ref("/akun_01").get());
  await assertFails(rudy.ref("/akun_02").get());

  // 3. Penghuni dilarang mengubah PIN aktif atau status loker
  await assertFails(rudy.ref("/akun_01/keadaan/kode_random").set("27D49999"));
  await assertFails(rudy.ref("/akun_01/keadaan/paket").set(0));

  // 4. ESP32 hanya boleh baca kode_random & transaction_id, serta update status + PIN + riwayat
  await assertSucceeds(esp32.ref("/akun_01/keadaan/kode_random").get());
  await assertFails(esp32.ref("/akun_01").get());
  await assertSucceeds(esp32.ref("/akun_01/keadaan").update({
    paket: 1,
    loker: "tertutup",
    fsm: "TERISI_TERKUNCI",
    gangguan: 0,
    version: 2,
    event_id: 2,
    transaction_id: "tx_1",
    active_tx_id: "tx_1",
    kode_random: "27D40000",
    ack: { request_id: 1, result: "OK", event_id: 2 },
  }));
  await assertSucceeds(esp32.ref("/riwayat/akun_01").push({
    type: "TERIMA_PAKET",
    fsm: "TERISI_TERKUNCI",
    timestamp: 1765500000000,
  }));

  await testEnv.cleanup();
  console.log("All Firebase Security Rules tests passed!");
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
