const loginView = document.getElementById("loginView");
const controlView = document.getElementById("controlView");

const passwordInput = document.getElementById("passwordInput");
const rememberCheck = document.getElementById("rememberCheck");
const loginBtn = document.getElementById("loginBtn");
const logoutBtn = document.getElementById("logoutBtn");
const refreshBtn = document.getElementById("refreshBtn");

const loginMessage = document.getElementById("loginMessage");
const controlMessage = document.getElementById("controlMessage");

const powerState = document.getElementById("powerState");
const modeState = document.getElementById("modeState");
const onlineState = document.getElementById("onlineState");
const updatedAt = document.getElementById("updatedAt");

const TOKEN_KEY = "aircon_token";

function getToken() {
  return localStorage.getItem(TOKEN_KEY);
}

function saveToken(token) {
  localStorage.setItem(TOKEN_KEY, token);
}

function removeToken() {
  localStorage.removeItem(TOKEN_KEY);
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

function renderState(state) {
  powerState.textContent = state.power || "-";
  modeState.textContent = state.mode || "-";
  onlineState.textContent = state.online ? "온라인" : "오프라인";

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
    const data = await fetch("/api/login", {
      method: "POST",
      headers: {
        "Content-Type": "application/json"
      },
      body: JSON.stringify({ password })
    }).then(async (res) => {
      const json = await res.json();

      if (!res.ok) {
        throw new Error(json.message || "로그인 실패");
      }

      return json;
    });

    if (rememberCheck.checked) {
      saveToken(data.token);
    } else {
      sessionStorage.setItem(TOKEN_KEY, data.token);
      localStorage.removeItem(TOKEN_KEY);
    }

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
    const data = await apiFetch("/api/command", {
      method: "POST",
      body: JSON.stringify({ command })
    });

    renderState(data.state);
    setControlMessage("명령을 전송했습니다.");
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
  sessionStorage.removeItem(TOKEN_KEY);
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

// 자동 로그인
window.addEventListener("load", async () => {
  const token = getToken();

  if (token) {
    showControl();
    await loadState();
  } else {
    showLogin();
  }
});

// PWA 서비스워커 등록
if ("serviceWorker" in navigator) {
  navigator.serviceWorker.register("/sw.js");
}