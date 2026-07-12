require("dotenv").config();

const express = require("express");
const cors = require("cors");
const jwt = require("jsonwebtoken");
const path = require("path");
const net = require("net");
const fs = require("fs");
const aedes = require("aedes")();
const mqtt = require("mqtt");

const app = express();

const HTTP_PORT = Number(process.env.PORT || 3000);
const MQTT_PORT = Number(process.env.MQTT_PORT || 1883);

const ADMIN_PASSWORD = process.env.ADMIN_PASSWORD || "1234";
const JWT_SECRET = process.env.JWT_SECRET || "change_this_secret";

const TOPIC_CMD = "room/cmd";
const TOPIC_STATE = "room/state";
const TOPIC_AVAILABILITY = "room/availability";

const ESP32_CLIENT_ID = "esp32-room-controller";
const STATE_FILE = path.join(__dirname, "state.json");

const defaultState = {
  online: false,
  light: {
    power: "unknown"
  },
  aircon: {
    power: "unknown",
    mode: "unknown"
  },
  fan: {
    power: "unknown",
    lastAction: "none"
  },
  sensor: {
    temperature: null,
    humidity: null
  },
  updatedAt: null
};

function cloneDefaultState() {
  return JSON.parse(JSON.stringify(defaultState));
}

function deepMerge(target, source) {
  const output = { ...target };

  for (const key of Object.keys(source || {})) {
    if (
      source[key] &&
      typeof source[key] === "object" &&
      !Array.isArray(source[key])
    ) {
      output[key] = deepMerge(output[key] || {}, source[key]);
    } else {
      output[key] = source[key];
    }
  }

  return output;
}

function loadState() {
  try {
    if (!fs.existsSync(STATE_FILE)) {
      return cloneDefaultState();
    }

    const raw = fs.readFileSync(STATE_FILE, "utf8");
    const parsed = JSON.parse(raw);

    return deepMerge(defaultState, {
      ...parsed,
      online: false
    });
  } catch (err) {
    console.error("Failed to load state:", err);
    return cloneDefaultState();
  }
}

let roomState = loadState();

function saveState() {
  try {
    fs.writeFileSync(STATE_FILE, JSON.stringify(roomState, null, 2));
  } catch (err) {
    console.error("Failed to save state:", err);
  }
}

// =======================
// MQTT Broker
// =======================

const mqttServer = net.createServer(aedes.handle);

mqttServer.on("error", (err) => {
  console.error("MQTT broker error:", err);
});

mqttServer.listen(MQTT_PORT, "0.0.0.0", () => {
  console.log(`MQTT broker running on port ${MQTT_PORT}`);
});

aedes.on("client", (client) => {
  console.log("MQTT client connected:", client?.id || "unknown");

  if (client?.id === ESP32_CLIENT_ID) {
    roomState.online = true;
    roomState.updatedAt = new Date().toISOString();
    saveState();
  }
});

aedes.on("clientDisconnect", (client) => {
  console.log("MQTT client disconnected:", client?.id || "unknown");

  if (client?.id === ESP32_CLIENT_ID) {
    roomState.online = false;
    roomState.updatedAt = new Date().toISOString();
    saveState();
  }
});

// =======================
// Server MQTT Client
// =======================

const mqttClient = mqtt.connect(`mqtt://127.0.0.1:${MQTT_PORT}`, {
  clientId: "room-control-server",
  reconnectPeriod: 2000
});

mqttClient.on("connect", () => {
  console.log("Server MQTT client connected");

  mqttClient.subscribe([TOPIC_STATE, TOPIC_AVAILABILITY], (err) => {
    if (err) {
      console.error("MQTT subscribe error:", err);
    }
  });
});

mqttClient.on("error", (err) => {
  console.error("Server MQTT client error:", err.message);
});

mqttClient.on("message", (topic, messageBuffer) => {
  const message = messageBuffer.toString();

  if (topic === TOPIC_STATE) {
    try {
      const parsed = JSON.parse(message);

      roomState = deepMerge(roomState, parsed);
      roomState.updatedAt = new Date().toISOString();

      saveState();
      console.log("Room state updated:", roomState);
    } catch (err) {
      console.error("Invalid state JSON:", message, err.message);
    }
  }

  if (topic === TOPIC_AVAILABILITY) {
    roomState.online = message === "online";
    roomState.updatedAt = new Date().toISOString();
    saveState();

    console.log("Room availability:", message);
  }
});

// =======================
// Express
// =======================

app.use(cors());
app.use(express.json({ limit: "32kb" }));
app.use(express.static(path.join(__dirname, "public")));

function authRequired(req, res, next) {
  const authHeader = req.headers.authorization || "";
  const token = authHeader.startsWith("Bearer ")
    ? authHeader.slice(7)
    : "";

  if (!token) {
    return res.status(401).json({
      ok: false,
      message: "로그인이 필요합니다."
    });
  }

  try {
    req.user = jwt.verify(token, JWT_SECRET);
    next();
  } catch (err) {
    return res.status(401).json({
      ok: false,
      message: "토큰이 만료되었거나 올바르지 않습니다."
    });
  }
}

// =======================
// API
// =======================

app.post("/api/login", (req, res) => {
  const { password } = req.body || {};

  if (typeof password !== "string" || password !== ADMIN_PASSWORD) {
    return res.status(401).json({
      ok: false,
      message: "비밀번호가 틀렸습니다."
    });
  }

  const token = jwt.sign(
    { role: "admin" },
    JWT_SECRET,
    { expiresIn: "365d" }
  );

  return res.json({
    ok: true,
    token
  });
});

app.get("/api/state", authRequired, (req, res) => {
  return res.json({
    ok: true,
    state: roomState
  });
});

app.post("/api/command", authRequired, (req, res) => {
  const { command } = req.body || {};

  const allowedCommands = [
    "light_on",
    "light_off",
    "light_toggle",

    "aircon_power_on",
    "aircon_power_off",
    "aircon_power_cool",
    "aircon_dry",

    "fan_power_toggle",
    "fan_vertical",
    "fan_horizontal",
    "fan_speed_down",
    "fan_speed_up",
    "fan_mode",

    "state_request"
  ];

  if (!allowedCommands.includes(command)) {
    return res.status(400).json({
      ok: false,
      message: "허용되지 않은 명령입니다."
    });
  }

  if (!roomState.online && command !== "state_request") {
    return res.status(409).json({
      ok: false,
      message: "ESP32가 오프라인입니다."
    });
  }

  mqttClient.publish(
    TOPIC_CMD,
    command,
    {
      qos: 0,
      retain: false
    },
    (err) => {
      if (err) {
        console.error("MQTT publish error:", err);
      }
    }
  );

  return res.json({
    ok: true,
    command,
    state: roomState
  });
});

app.post("/api/logout", authRequired, (req, res) => {
  return res.json({ ok: true });
});

app.get("*", (req, res) => {
  res.sendFile(path.join(__dirname, "public", "index.html"));
});

app.listen(HTTP_PORT, "0.0.0.0", () => {
  console.log(`HTTP server running on port ${HTTP_PORT}`);
  console.log(`Open: http://localhost:${HTTP_PORT}`);
});
