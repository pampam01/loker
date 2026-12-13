// Salin menjadi firebase-config.js dan isi dengan Web SDK config dari Firebase Console.
// Catatan: apiKey Web adalah pengenal publik proyek, bukan secret admin.
export const firebaseConfig = {
  apiKey: "ISI_FIREBASE_WEB_API_KEY",
  authDomain: "azkafirebase-edi3.firebaseapp.com",
  databaseURL: "https://azkafirebase-edi3-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "azkafirebase-edi3",
};

// Petakan UID asli dari Firebase Authentication ke akun loker masing-masing penghuni.
export const UID_TO_LOCKER = {
  UID_RUDY:   { account: "akun_01", label: "Loker 1 (ATAS) — Rudy" },
  UID_FARHAN: { account: "akun_02", label: "Loker 2 (TENGAH) — Farhan" },
  UID_HENGKY: { account: "akun_03", label: "Loker 3 (BAWAH) — Hengky" },
};
