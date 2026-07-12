const loginView = document.getElementById("loginView");
const controlView = document.getElementById("controlView");

const passwordInput = document.getElementById("passwordInput");
const rememberCheck = document.getElementById("rememberCheck");
const loginBtn = document.getElementById("loginBtn");
const logoutBtn = document.getElementById("logoutBtn");
const refreshBtn = document.getElementById("refreshBtn");

const loginMessage = document.getElementById("loginMessage");
const controlMessage = document.getElementById("controlMessage");

const onlineState = document.getElementById("onlineState");
const lightState = document.getElementById("lightState");
const airconPowerState = document.getElementById("airconPowerState");
const airconModeState = document.getElementById("airconModeState");
const temperatureState = document.getElementById("temperatureState");
const humidityState = document.getElementById("humidityState");
const updatedAt = document.getElementById("updatedAt");

const TOKEN_KEY = "room_control_token";

function getToken() {
  return localStorage.getItem(TOKEN_KEY) || sessionStorage.getItem(TOKEN_KEY);
}

function saveToken(token, remember) {
  if (remember) {
    localStorage.setItem(TOKEN_KEY, token);
    sessionStorage.removeItem(TOKEN_KEY);
  } else {
    sessionStorage.setItem(TOKEN_KEY, token);
    localStorage.removeItem(TOKEN_KEY);
  }
}

function removeToken() {
  localStorage.removeItem(TOKEN_KEY);
  sessionStorage.removeItem(TOKEN_KEY);
}

function showLogin() {
  loginView.classList.remove("hidden");
  controlView.classList.add("hidden");
}

function showControl() {
  loginView.classList.add("hidden");
  controlView.classList.remove("hidden");
}

function setLoginMessage(text) {
  loginMessage.textContent = text;
}

function setControlMessage(text) {
  controlMessage.textContent = text;
}

async function apiFetch(url, options = {}) {
  const token = getToken();

  const headers = {
    "Content-Type": "application/json",
    ...(options.headers || {})
  };

  if (token) {
    headers.Authorization = `Bearer ${token}`;
  }

  const res = await fetch(url, {
    ...options,
    headers
  });

  const data = await res.json().catch(() => ({}));

  if (!res.ok) {
    throw new Error(data.message || "요청 실패");
  }

  return data;
}

function formatPower(value) {
  if (value === "on") return "켜짐";
  if (value === "off") return "꺼짐";
  if (value === "unknown") return "알 수 없음";
  return value || "-";
}

function formatMode(value) {
  if (value === "cool") return "냉방";
  if (value === "power_cool") return "파워냉방";
  if (value === "dry") return "제습";
  if (value === "off") return "꺼짐";
  if (value === "unknown") return "알 수 없음";
  return value || "-";
}

function renderState(state) {
  onlineState.textContent = state.online ? "온라인" : "오프라인";

  lightState.textContent = formatPower(state.light?.power);

  airconPowerState.textContent = formatPower(state.aircon?.power);
  airconModeState.textContent = formatMode(state.aircon?.mode);

  const temperature = state.sensor?.temperature;
  const humidity = state.sensor?.humidity;

  if (temperature === null || temperature === undefined) {
    temperatureState.textContent = "-";
  } else {
    temperatureState.textContent = `${Number(temperature).toFixed(1)} °C`;
  }

  if (humidity === null || humidity === undefined) {
    humidityState.textContent = "-";
  } else {
    humidityState.textContent = `${Number(humidity).toFixed(1)} %`;
  }

  if (state.updatedAt) {
    const date = new Date(state.updatedAt);
    updatedAt.textContent = date.toLocaleString("ko-KR");
  } else {
    updatedAt.textContent = "-";
  }
}

async function login() {
  const password = passwordInput.value.trim();

  if (!password) {
    setLoginMessage("비밀번호를 입력하세요.");
    return;
  }

  setLoginMessage("로그인 중...");

  try {
    const res = await fetch("/api/login", {
      method: "POST",
      headers: {
        "Content-Type": "application/json"
      },
      body: JSON.stringify({ password })
    });

    const data = await res.json();

    if (!res.ok) {
      throw new Error(data.message || "로그인 실패");
    }

    saveToken(data.token, rememberCheck.checked);

    setLoginMessage("");
    showControl();
    await loadState();
  } catch (err) {
    setLoginMessage(err.message);
  }
}

async function loadState() {
  setControlMessage("상태 확인 중...");

  try {
    const data = await apiFetch("/api/state");
    renderState(data.state);
    setControlMessage("");
  } catch (err) {
    setControlMessage(err.message);
    removeToken();
    showLogin();
  }
}

async function sendCommand(command) {
  setControlMessage("명령 전송 중...");

  try {
    await apiFetch("/api/command", {
      method: "POST",
      body: JSON.stringify({ command })
    });

    setControlMessage("명령을 전송했습니다.");

    setTimeout(() => {
      loadState();
    }, 500);
  } catch (err) {
    setControlMessage(err.message);
  }
}

loginBtn.addEventListener("click", login);

passwordInput.addEventListener("keydown", (e) => {
  if (e.key === "Enter") {
    login();
  }
});

logoutBtn.addEventListener("click", () => {
  removeToken();
  passwordInput.value = "";
  showLogin();
});

refreshBtn.addEventListener("click", loadState);

document.querySelectorAll("[data-command]").forEach((button) => {
  button.addEventListener("click", () => {
    const command = button.dataset.command;
    sendCommand(command);
  });
});

window.addEventListener("load", async () => {
  const token = getToken();

  if (token) {
    showControl();
    await loadState();
  } else {
    showLogin();
  }
});

setInterval(() => {
  if (!controlView.classList.contains("hidden") && getToken()) {
    loadState();
  }
}, 5000);

if ("serviceWorker" in navigator) {
  navigator.serviceWorker.register("/sw.js");
}