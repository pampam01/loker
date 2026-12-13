import { initializeApp } from "https://www.gstatic.com/firebasejs/10.14.1/firebase-app.js";
import {
  getAuth,
  onAuthStateChanged,
  signInWithEmailAndPassword,
  signOut,
} from "https://www.gstatic.com/firebasejs/10.14.1/firebase-auth.js";
import {
  getDatabase,
  limitToLast,
  onValue,
  query,
  ref,
} from "https://www.gstatic.com/firebasejs/10.14.1/firebase-database.js";
import { firebaseConfig, UID_TO_LOCKER } from "./firebase-config.js";

const app = initializeApp(firebaseConfig);
const auth = getAuth(app);
const db = getDatabase(app);

const loginCard = document.getElementById("loginCard");
const dashboardSection = document.getElementById("dashboardSection");
const logoutBtn = document.getElementById("logoutBtn");
const loginForm = document.getElementById("loginForm");
const loginSubmitBtn = document.getElementById("loginSubmitBtn");
const loginError = document.getElementById("loginError");

const lockerSlot = document.getElementById("lockerSlot");
const ownerName = document.getElementById("ownerName");
const statusPill = document.getElementById("statusPill");
const alarmBanner = document.getElementById("alarmBanner");
const pinValue = document.getElementById("pinValue");
const copyPinBtn = document.getElementById("copyPinBtn");
const paketValue = document.getElementById("paketValue");
const pintuValue = document.getElementById("pintuValue");
const historyList = document.getElementById("historyList");

let unsubLocker = null;
let unsubHistory = null;
let activePin = "";

const FSM_LABELS = {
  KOSONG:          { text: "Kosong",        cls: "pill-ok" },
  PENERIMAAN:      { text: "Menerima",      cls: "pill-info" },
  TERISI_TERKUNCI: { text: "Terkunci",      cls: "pill-info" },
  AKSES_SAH:       { text: "Dibuka",        cls: "pill-warn" },
  GANGGUAN:        { text: "Gangguan",      cls: "pill-danger" },
  RECOVERY:        { text: "Menyiapkan",    cls: "" },
};

const HISTORY_LABELS = {
  TERIMA_PAKET: "Paket masuk",
  AMBIL_PAKET:  "Paket diambil",
  GANGGUAN:     "Peringatan gangguan",
};

function detachListeners() {
  if (unsubLocker) { unsubLocker(); unsubLocker = null; }
  if (unsubHistory) { unsubHistory(); unsubHistory = null; }
}

copyPinBtn.addEventListener("click", async () => {
  if (!activePin) return;
  try {
    await navigator.clipboard.writeText(activePin);
    copyPinBtn.textContent = "Tersalin";
    setTimeout(() => { copyPinBtn.textContent = "Salin"; }, 1500);
  } catch (_) {
    copyPinBtn.textContent = "Gagal";
  }
});

loginForm.addEventListener("submit", async (ev) => {
  ev.preventDefault();
  loginError.textContent = "";
  loginSubmitBtn.disabled = true;
  const email = document.getElementById("emailInput").value.trim();
  const password = document.getElementById("passwordInput").value;
  try {
    await signInWithEmailAndPassword(auth, email, password);
  } catch (_) {
    loginError.textContent = "Email atau kata sandi salah.";
  } finally {
    loginSubmitBtn.disabled = false;
  }
});

logoutBtn.addEventListener("click", async () => {
  detachListeners();
  await signOut(auth);
});

onAuthStateChanged(auth, (user) => {
  detachListeners();
  activePin = "";

  if (!user) {
    loginCard.classList.remove("hidden");
    dashboardSection.classList.add("hidden");
    logoutBtn.classList.add("hidden");
    return;
  }

  const mapping = UID_TO_LOCKER[user.uid];
  if (!mapping) {
    loginError.textContent = "Akun belum terhubung ke loker.";
    signOut(auth);
    return;
  }

  loginCard.classList.add("hidden");
  dashboardSection.classList.remove("hidden");
  logoutBtn.classList.remove("hidden");

  const parts = mapping.label.split("—");
  lockerSlot.textContent = (parts[0] || mapping.account).trim();
  ownerName.textContent = (parts[1] || mapping.label).trim();

  const stateRef = ref(db, `/${mapping.account}/keadaan`);
  unsubLocker = onValue(stateRef, (snap) => {
    const k = snap.val() || {};
    const fsm = String(k.fsm || "KOSONG");
    const paket = Number(k.paket || 0);
    const gangguan = Number(k.gangguan || 0);

    const badge = FSM_LABELS[fsm] || { text: fsm, cls: "" };
    statusPill.textContent = badge.text;
    statusPill.className = badge.cls ? `pill ${badge.cls}` : "pill";

    alarmBanner.classList.toggle("hidden", gangguan !== 1 && fsm !== "GANGGUAN");

    paketValue.textContent = paket === 1 ? "Ada paket" : "Kosong";
    pintuValue.textContent = k.loker === "terbuka" ? "Terbuka" : "Tertutup";

    const hasPin = paket === 1 && typeof k.kode_random === "string" && k.kode_random.length === 8;
    activePin = hasPin ? k.kode_random : "";
    pinValue.textContent = hasPin ? activePin : "Belum ada paket";
    pinValue.classList.toggle("is-empty", !hasPin);
    copyPinBtn.classList.toggle("hidden", !hasPin);
  });

  const histRef = query(ref(db, `/riwayat/${mapping.account}`), limitToLast(8));
  unsubHistory = onValue(histRef, (snap) => {
    const data = snap.val();
    historyList.textContent = "";
    if (!data) {
      const li = document.createElement("li");
      li.className = "empty-row";
      li.textContent = "Belum ada aktivitas.";
      historyList.appendChild(li);
      return;
    }

    const items = Object.values(data).reverse();
    for (const item of items) {
      const li = document.createElement("li");
      const label = document.createElement("span");
      label.textContent = HISTORY_LABELS[item.type] || item.type || "Aktivitas";

      const time = document.createElement("span");
      time.className = "history-time";
      time.textContent = item.timestamp
        ? new Date(item.timestamp).toLocaleString("id-ID", {
            day: "2-digit",
            month: "short",
            hour: "2-digit",
            minute: "2-digit",
          })
        : "-";

      li.appendChild(label);
      li.appendChild(time);
      historyList.appendChild(li);
    }
  });
});
