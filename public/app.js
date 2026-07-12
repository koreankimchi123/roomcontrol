const loginView = document.getElementById("loginView");
const controlView = document.getElementById("controlView");

const passwordInput = document.getElementById("passwordInput");
const rememberCheck = document.getElementById("rememberCheck");
const loginBtn = document.getElementById("loginBtn");
const logoutBtn = document.getElementById("logoutBtn");
const refreshBtn = document.getElementById("refreshBtn");
const refreshIco = document.getElementById("refreshIco");

const loginMessage = document.getElementById("loginMessage");
const controlMessage = document.getElementById("controlMessage");

const powerState = document.getElementById("powerState");
const modeState = document.getElementById("modeState");
const temperatureState = document.getElementById("temperatureState");
const humidityState = document.getElementById("humidityState");
const onlineState = document.getElementById("onlineState");
const updatedAt = document.getElementById("updatedAt");

const display = document.getElementById("display");
const onlineDot = document.getElementById("onlineDot");
const powerBadge = document.getElementById("powerBadge");
const bigStatus = document.getElementById("bigStatus");
const bigIcon = document.getElementById("bigIcon");

const lightState = document.getElementById("lightState");
const lightCard = document.getElementById("lightCard");
const lightBulb = document.getElementById("lightBulb");

const fanState = document.getElementById("fanState");
const fanLastAction = document.getElementById("fanLastAction");
const fanCard = document.getElementById("fanCard");
const fanIcon = document.getElementById("fanIcon");

const TOKEN_KEY = "aircon_token";

// 에어컨 IR 명령을 웹에서 한 번 더 보낼 때의 간격
const COMMAND_REPEAT_DELAY_MS = 700;

// 명령을 보낸 뒤 ESP32가 MQTT 상태를 갱신할 시간
const REFRESH_AFTER_COMMAND_MS = 800;

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function getToken() {
  return localStorage.getItem(TOKEN_KEY) || sessionStorage.getItem(TOKEN_KEY);
}

function saveToken(token) {
  localStorage.setItem(TOKEN_KEY, token);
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
    headers,
    cache: "no-store"
  });

  const data = await res.json().catch(() => ({}));

  if (!res.ok) {
    throw new Error(data.message || "요청 실패");
  }

  return data;
}

// 에어컨 명령만 2회 전송한다.
// 선풍기 전원은 토글 신호이므로 fan_ 명령은 절대 2회 보내면 안 된다.
function shouldSendTwice(command) {
  return command.startsWith("aircon_");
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

function formatFanAction(value) {
  const labels = {
    none: "최근 명령 없음",
    power: "전원 명령",
    vertical: "상하바람 변경",
    horizontal: "좌우바람 변경",
    speed_down: "풍량 낮춤",
    speed_up: "풍량 높임",
    mode: "모드 변경"
  };

  return labels[value] || value || "최근 명령 없음";
}

function isOnValue(value) {
  if (!value) return false;

  const normalized = String(value).toLowerCase();

  return (
    normalized === "on" ||
    normalized.includes("켜") ||
    normalized.includes("cool") ||
    normalized.includes("dry") ||
    normalized.includes("냉방") ||
    normalized.includes("제습")
  );
}

function renderState(state = {}) {
  const online = Boolean(state.online);

  const airconPower = state.aircon?.power;
  const airconMode = state.aircon?.mode;
  const lightPower = state.light?.power;

  const fanPower = state.fan?.power;
  const lastFanAction = state.fan?.lastAction;

  const temperature = state.sensor?.temperature;
  const humidity = state.sensor?.humidity;

  const powerLabel = formatPower(airconPower);
  const modeLabel = formatMode(airconMode);
  const lightLabel = formatPower(lightPower);
  const fanLabel = formatPower(fanPower);

  powerState.textContent = powerLabel;
  modeState.textContent = modeLabel;
  lightState.textContent = lightLabel;
  fanState.textContent = fanLabel;
  fanLastAction.textContent = formatFanAction(lastFanAction);
  onlineState.textContent = online ? "온라인" : "오프라인";

  if (temperature === null || temperature === undefined || Number.isNaN(Number(temperature))) {
    temperatureState.textContent = "-";
  } else {
    temperatureState.textContent = `${Number(temperature).toFixed(1)}°C`;
  }

  if (humidity === null || humidity === undefined || Number.isNaN(Number(humidity))) {
    humidityState.textContent = "-";
  } else {
    humidityState.textContent = `${Number(humidity).toFixed(1)}%`;
  }

  if (state.updatedAt) {
    const date = new Date(state.updatedAt);
    updatedAt.textContent = Number.isNaN(date.getTime())
      ? "-"
      : date.toLocaleString("ko-KR");
  } else {
    updatedAt.textContent = "-";
  }

  const acOn = isOnValue(airconPower) || isOnValue(airconMode);
  const lightOn = isOnValue(lightPower);
  const fanOn = isOnValue(fanPower);

  onlineDot.classList.toggle("online", online);
  onlineDot.classList.toggle("offline", !online);

  powerBadge.classList.remove("on", "off");
  powerBadge.classList.add(acOn ? "on" : "off");

  display.classList.toggle("is-on", acOn);

  if (!acOn) {
    bigStatus.textContent = "전원 꺼짐";
  } else if (modeLabel && modeLabel !== "-") {
    bigStatus.textContent = modeLabel;
  } else {
    bigStatus.textContent = "작동 중";
  }

  const isDry =
    String(airconMode || "").includes("dry") ||
    modeLabel.includes("제습");

  bigIcon.classList.toggle("dry", isDry);

  lightCard.classList.toggle("is-on", lightOn);
  if (lightBulb) {
    lightBulb.classList.toggle("is-on", lightOn);
  }

  fanCard.classList.toggle("is-on", fanOn);
  if (fanIcon) {
    fanIcon.classList.toggle("is-on", fanOn);
  }
}

async function login() {
  const password = passwordInput.value.trim();

  if (!password) {
    setLoginMessage("비밀번호를 입력하세요.");
    return;
  }

  loginBtn.disabled = true;
  setLoginMessage("로그인 중...");

  try {
    const res = await fetch("/api/login", {
      method: "POST",
      headers: {
        "Content-Type": "application/json"
      },
      body: JSON.stringify({ password }),
      cache: "no-store"
    });

    const data = await res.json().catch(() => ({}));

    if (!res.ok) {
      throw new Error(data.message || "로그인 실패");
    }

    if (rememberCheck.checked) {
      saveToken(data.token);
      sessionStorage.removeItem(TOKEN_KEY);
    } else {
      sessionStorage.setItem(TOKEN_KEY, data.token);
      localStorage.removeItem(TOKEN_KEY);
    }

    setLoginMessage("");
    passwordInput.value = "";
    showControl();
    await loadState();
  } catch (err) {
    setLoginMessage(err.message);
  } finally {
    loginBtn.disabled = false;
  }
}

async function loadState(options = {}) {
  const { silent = false } = options;

  if (!silent) {
    setControlMessage("상태 확인 중...");
  }

  if (refreshIco) {
    refreshIco.classList.add("spin");
  }

  try {
    const data = await apiFetch("/api/state");
    renderState(data.state);

    if (!silent) {
      setControlMessage("");
    }
  } catch (err) {
    setControlMessage(err.message);

    if (/로그인|토큰/.test(err.message)) {
      removeToken();
      showLogin();
    }
  } finally {
    if (refreshIco) {
      refreshIco.classList.remove("spin");
    }
  }
}

async function sendCommand(command, button) {
  setControlMessage("명령 전송 중...");

  if (button) {
    button.disabled = true;
  }

  try {
    const firstData = await apiFetch("/api/command", {
      method: "POST",
      body: JSON.stringify({ command })
    });

    if (firstData.state) {
      renderState(firstData.state);
    }

    // 에어컨 명령만 같은 명령을 한 번 더 보낸다.
    if (shouldSendTwice(command)) {
      setControlMessage("IR 신호 재전송 중...");
      await sleep(COMMAND_REPEAT_DELAY_MS);

      await apiFetch("/api/command", {
        method: "POST",
        body: JSON.stringify({ command })
      });
    }

    setControlMessage("상태 새로고침 중...");
    await sleep(REFRESH_AFTER_COMMAND_MS);
    await loadState({ silent: true });

    setControlMessage("명령을 전송했습니다.");
  } catch (err) {
    setControlMessage(err.message);
  } finally {
    if (button) {
      button.disabled = false;
    }
  }
}

loginBtn.addEventListener("click", login);

passwordInput.addEventListener("keydown", (event) => {
  if (event.key === "Enter" && !event.isComposing && event.keyCode !== 229) {
    login();
  }
});

logoutBtn.addEventListener("click", () => {
  removeToken();
  passwordInput.value = "";
  setControlMessage("");
  showLogin();
});

refreshBtn.addEventListener("click", () => loadState());

document.querySelectorAll("[data-command]").forEach((button) => {
  button.addEventListener("click", () => {
    sendCommand(button.dataset.command, button);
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

// 앱을 켜 둔 동안 5초마다 조용히 상태를 갱신한다.
setInterval(() => {
  if (!controlView.classList.contains("hidden") && getToken()) {
    loadState({ silent: true });
  }
}, 5000);

if ("serviceWorker" in navigator) {
  window.addEventListener("load", () => {
    navigator.serviceWorker.register("/sw.js").catch((err) => {
      console.error("Service worker registration failed:", err);
    });
  });
}
