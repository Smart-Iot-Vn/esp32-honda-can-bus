/**
 * main.js - App coordinator for ESP32-C3 CAN Reader & ESP-NOW Simulator
 */
document.addEventListener("DOMContentLoaded", () => {
    const serial = new SerialService();
    const cluster = new GaugeCluster();
    const sim = new SimulationController();
    const audio = new EngineAudio();

    const unlockAudio = () => {
        audio.init();
        window.removeEventListener("click", unlockAudio);
        window.removeEventListener("keydown", unlockAudio);
    };
    window.addEventListener("click", unlockAudio);
    window.addEventListener("keydown", unlockAudio);

    // DOM Elements
    const btnConnect = document.getElementById("btnConnect");
    const baudRateSelect = document.getElementById("baudRateSelect");
    const statusDot = document.getElementById("statusDot");
    const statusText = document.getElementById("statusText");
    const espnowPillDot = document.getElementById("espnowPillDot");
    const espnowStatsText = document.getElementById("espnowStatsText");

    const chkEngineSound = document.getElementById("chkEngineSound");
    const soundIcon = document.getElementById("soundIcon");

    const digitalRpm = document.getElementById("digitalRpm");
    const digitalSpeed = document.getElementById("digitalSpeed");
    const meterTps = document.getElementById("meterTps");
    const tpsBarFill = document.getElementById("tpsBarFill");
    const meterCoolant = document.getElementById("meterCoolant");
    const meterVoltage = document.getElementById("meterVoltage");
    const meterLoad = document.getElementById("meterLoad");
    const meterMap = document.getElementById("meterMap");
    const meterTiming = document.getElementById("meterTiming");
    const meterStft = document.getElementById("meterStft");
    const meterInj = document.getElementById("meterInj");

    const milIndicator = document.getElementById("milIndicator");
    const absIndicator = document.getElementById("absIndicator");
    const nowIndicator = document.getElementById("nowIndicator");

    const btnEngineStart = document.getElementById("btnEngineStart");
    const engineBtnStatus = document.getElementById("engineBtnStatus");
    const engineStatusDesc = document.getElementById("engineStatusDesc");

    const sliderMasterThrottle = document.getElementById("sliderMasterThrottle");
    const valMasterThrottle = document.getElementById("valMasterThrottle");
    const chkSpringReturn = document.getElementById("chkSpringReturn");

    const selectStreamProfile = document.getElementById("selectStreamProfile");
    const chkEspNowTx = document.getElementById("chkEspNowTx");
    const chkEcoMode = document.getElementById("chkEcoMode");

    const sliderRpm = document.getElementById("sliderRpm");
    const valRpm = document.getElementById("valRpm");
    const sliderSpeed = document.getElementById("sliderSpeed");
    const valSpeed = document.getElementById("valSpeed");
    const sliderThrottle = document.getElementById("sliderThrottle");
    const valThrottle = document.getElementById("valThrottle");
    const sliderCoolant = document.getElementById("sliderCoolant");
    const valCoolant = document.getElementById("valCoolant");
    const sliderVoltage = document.getElementById("sliderVoltage");
    const valVoltage = document.getElementById("valVoltage");
    const sliderMap = document.getElementById("sliderMap");
    const valMap = document.getElementById("valMap");
    const sliderTiming = document.getElementById("sliderTiming");
    const valTiming = document.getElementById("valTiming");

    const chkMil = document.getElementById("chkMil");
    const selectDtc = document.getElementById("selectDtc");

    const terminalLog = document.getElementById("terminalLog");
    const chkAutoScroll = document.getElementById("chkAutoScroll");
    const btnClearLog = document.getElementById("btnClearLog");
    const txtCommand = document.getElementById("txtCommand");
    const btnSend = document.getElementById("btnSend");

    function escapeHtml(str) {
        return str.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    function appendLog(text, type = "info") {
        const entry = document.createElement("div");
        entry.className = `log-entry ${type}`;

        const time = new Date().toLocaleTimeString("vi-VN", { hour12: false });
        entry.innerHTML = `<span class="time">[${time}]</span> ${escapeHtml(text)}`;

        terminalLog.appendChild(entry);
        while (terminalLog.children.length > 80) {
            terminalLog.removeChild(terminalLog.firstChild);
        }

        if (chkAutoScroll.checked) {
            terminalLog.scrollTop = terminalLog.scrollHeight;
        }
    }

    function buildFullSyncCommands(state) {
        return [
            `#SET STREAM ${state.streamProfile}`,
            `#SET ECO ${state.ecoMode ? "ON" : "OFF"}`,
            `#SET TX ${state.espNowTx ? "ON" : "OFF"}`,
            `#SET ENGINE ${sim.isEngineRunning ? 1 : 0}`,
            `#SET RPM ${state.rpm}`,
            `#SET SPEED ${state.speed}`,
            `#SET THROTTLE ${state.throttle}`,
            `#SET COOLANT ${state.coolant}`,
            `#SET VOLTAGE ${state.voltage.toFixed(1)}`,
            `#SET MAP ${state.map}`,
            `#SET TIMING ${state.timing.toFixed(1)}`,
            `#SET IAT ${state.iat}`,
            `#SET STFT ${state.stft.toFixed(1)}`,
            `#SET MILDIST ${state.milDist}`,
            `#SET MIL ${state.mil ? 1 : 0}`,
            `#SET DTC ${state.dtc}`
        ].join("\r") + "\r";
    }

    // Bind Serial Callbacks
    serial.onConnect = () => {
        statusDot.classList.add("connected");
        statusText.textContent = "Đã kết nối ESP32-C3";
        btnConnect.textContent = "Ngắt kết nối";
        btnConnect.classList.remove("btn-primary");
        btnConnect.classList.add("btn-secondary");
        appendLog(`Đã mở cổng Serial (${baudRateSelect.value} bps). Đang đồng bộ trạng thái tới ESP32-C3...`, "info");

        setTimeout(async () => {
            try {
                await serial.write("#CONNECT\r" + buildFullSyncCommands(sim.state));
            } catch (e) {}
        }, 180);
    };

    serial.onDisconnect = () => {
        statusDot.classList.remove("connected");
        statusText.textContent = "Chưa kết nối";
        btnConnect.textContent = "Kết nối Serial";
        btnConnect.classList.remove("btn-secondary");
        btnConnect.classList.add("btn-primary");
        espnowPillDot.classList.remove("active");
        nowIndicator.classList.remove("active");
        espnowStatsText.textContent = "CH2 • 0 fps • TX 0";
        appendLog("Đã đóng kết nối Serial.", "info");
    };

    serial.onError = (err) => {
        appendLog(`Lỗi Serial: ${err.message}`, "error");
    };

    serial.onDataReceived = (data) => {
        const raw = data.trim();
        if (!raw) return;

        // Parse live stats: #STAT FPS=60 TX=1234 FAIL=0 CH=2 PROFILE=HONDA_UDS ECO=1 TEMP=41.5
        if (raw.startsWith("#STAT ")) {
            const fpsMatch = raw.match(/FPS=(\d+)/);
            const txMatch = raw.match(/TX=(\d+)/);
            const failMatch = raw.match(/FAIL=(\d+)/);
            const chMatch = raw.match(/CH=(\d+)/);
            const ecoMatch = raw.match(/ECO=(\d+)/);
            const tempMatch = raw.match(/TEMP=([\d.-]+)/);
            const fps = fpsMatch ? fpsMatch[1] : "0";
            const tx = txMatch ? txMatch[1] : "0";
            const fail = failMatch ? parseInt(failMatch[1], 10) : 0;
            const ch = chMatch ? chMatch[1] : "2";
            const ecoTag = (ecoMatch && ecoMatch[1] === "1") ? "ECO" : "TURBO";
            const tempStr = tempMatch ? ` • ${tempMatch[1]}°C` : "";

            espnowStatsText.textContent = fail > 0
                ? `CH${ch} • ${ecoTag} • ${fps} fps • TX ${tx} (Err ${fail})${tempStr}`
                : `CH${ch} • ${ecoTag} • ${fps} fps • TX ${tx}${tempStr}`;

            const txActive = sim.state.espNowTx && serial.isConnected;
            espnowPillDot.classList.toggle("active", txActive);
            nowIndicator.classList.toggle("active", txActive);
            return;
        }

        // Dashboard gửi lệnh Mode 04 xóa lỗi DTC qua ESP-NOW -> đồng bộ UI
        if (raw === "#EVENT DTC_CLEARED") {
            sim.state.mil = false;
            sim.state.dtc = "NONE";
            sim.onStateChange(sim.state, null);
            appendLog("Dashboard đã gửi Mode 04 Clear DTC -> Đã tắt đèn MIL & xóa lỗi!", "info");
            return;
        }

        // Nút BOOT trên ESP32-C3 đổi preset / profile
        if (raw.startsWith("#EVENT PRESET ")) {
            const name = raw.substring(14).trim().toLowerCase();
            sim.applyPreset(name, false);
            sim.onStateChange(sim.state, null);
            appendLog(`Nút BOOT ESP32-C3 -> Preset: ${name.toUpperCase()}`, "info");
            return;
        }

        if (raw.startsWith("#EVENT PROFILE ")) {
            const prof = raw.substring(15).trim();
            sim.updateParam("streamProfile", prof, false);
            sim.onStateChange(sim.state, null);
            appendLog(`Nút BOOT ESP32-C3 -> Profile: ${prof}`, "info");
            return;
        }

        if (raw.startsWith("[REQ] ")) {
            appendLog(raw, "rx");
            return;
        }

        if (raw.startsWith("#OK") || raw.startsWith("#ERR")) {
            appendLog(raw, raw.startsWith("#ERR") ? "error" : "info");
            return;
        }

        appendLog(raw, "rx");
    };

    btnConnect.addEventListener("click", async () => {
        if (serial.isConnected) {
            try {
                await serial.write("#DISCONNECT\r");
            } catch (e) {}
            await serial.disconnect();
        } else {
            try {
                await serial.connect(baudRateSelect.value);
            } catch (err) {
                // Handled in serial.onError
            }
        }
    });

    // State Change -> UI + Serial Sync
    let syncDebounceTimer = null;
    let syncThrottleTimer = null;
    let lastThrottleSyncTime = 0;

    function getThrottleStatusDesc(throttle) {
        if (throttle <= 0) return "Cầm chừng (Idle)";
        if (throttle <= 15) return "Chớm ga (Bắt côn)";
        if (throttle <= 50) return "Chạy phố (Đô thị)";
        if (throttle <= 85) return "Tăng tốc mạnh";
        return "Hết ga (Kịch kim)";
    }

    function updateEngineStartUI(isRunning) {
        if (!btnEngineStart) return;
        if (isRunning) {
            btnEngineStart.classList.add("running");
            engineBtnStatus.textContent = "STOP";
            engineStatusDesc.textContent = "ĐANG NỔ MÁY";
            engineStatusDesc.classList.add("running");
            if (sliderMasterThrottle) {
                sliderMasterThrottle.disabled = false;
            }
        } else {
            btnEngineStart.classList.remove("running");
            engineBtnStatus.textContent = "START";
            engineStatusDesc.textContent = "ĐÃ TẮT MÁY";
            engineStatusDesc.classList.remove("running");
            if (sliderMasterThrottle) {
                sliderMasterThrottle.value = 0;
                sliderMasterThrottle.disabled = true;
            }
        }
    }

    sim.onStateChange = (state, changedParam) => {
        updateEngineStartUI(sim.isEngineRunning);

        cluster.setRpm(state.rpm);
        cluster.setSpeed(state.speed);

        digitalRpm.textContent = state.rpm.toLocaleString();
        digitalSpeed.textContent = state.speed;
        digitalRpm.classList.toggle("redline", state.rpm >= 8500);

        meterTps.textContent = `${state.throttle.toFixed(1)} %`;
        tpsBarFill.style.width = `${state.throttle}%`;

        meterCoolant.textContent = `${state.coolant} °C`;
        meterVoltage.textContent = `${state.voltage.toFixed(1)} V`;
        meterLoad.textContent = `${state.engineLoad} %`;
        meterMap.textContent = `${state.map} kPa`;
        meterTiming.textContent = `${state.timing.toFixed(1)} °BTDC`;
        meterStft.textContent = `${state.stft >= 0 ? "+" : ""}${state.stft.toFixed(1)} %`;
        meterInj.textContent = `${state.injectorRaw} us`;

        milIndicator.classList.toggle("active", state.mil);
        const isAbsFault = state.mil && (state.dtc.startsWith("C") || state.dtc === "U0121");
        absIndicator.classList.toggle("active", isAbsFault);

        if (sim.isEngineRunning) {
            if (!audio.isEngineRunning && !audio.isStarting) {
                audio.startEngine(state.rpm);
            } else {
                audio.update(state.rpm, state.throttle, true);
            }
        } else if (audio.isEngineRunning) {
            audio.stopEngine();
        }

        if (sliderMasterThrottle && changedParam !== "THROTTLE_AUTO") {
            if (sim.isEngineRunning) {
                const approxMaster = Math.max(0, Math.min(100, Math.round((state.throttle - 9.8) / 0.9)));
                sliderMasterThrottle.value = approxMaster;
            } else {
                sliderMasterThrottle.value = 0;
            }
        }
        if (valMasterThrottle) {
            valMasterThrottle.textContent = sim.isEngineRunning
                ? `${state.throttle.toFixed(1)} % (${getThrottleStatusDesc(state.throttle)})`
                : "0 % (Tắt máy)";
        }

        sliderRpm.value = state.rpm;
        valRpm.textContent = `${state.rpm} RPM`;

        sliderSpeed.value = state.speed;
        valSpeed.textContent = `${state.speed} km/h`;

        sliderThrottle.value = state.throttle;
        valThrottle.textContent = `${state.throttle.toFixed(1)} %`;

        sliderCoolant.value = state.coolant;
        valCoolant.textContent = `${state.coolant} °C`;

        sliderVoltage.value = state.voltage;
        valVoltage.textContent = `${state.voltage.toFixed(1)} V`;

        sliderMap.value = state.map;
        valMap.textContent = `${state.map} kPa`;

        sliderTiming.value = state.timing;
        valTiming.textContent = `${state.timing.toFixed(1)} °BTDC`;

        chkMil.checked = state.mil;
        selectDtc.value = state.dtc;
        selectStreamProfile.value = state.streamProfile;
        chkEspNowTx.checked = state.espNowTx;
        if (chkEcoMode) chkEcoMode.checked = state.ecoMode;

        // Sync down to ESP32-C3 via Web Serial
        if (serial.isConnected && changedParam) {
            if (changedParam === "ALL") {
                serial.write(buildFullSyncCommands(state)).catch(() => {});
            } else if (changedParam === "THROTTLE_AUTO") {
                clearTimeout(syncThrottleTimer);
                const now = Date.now();
                if (now - lastThrottleSyncTime > 65) {
                    lastThrottleSyncTime = now;
                    const cmds = [
                        `#SET RPM ${state.rpm}`,
                        `#SET SPEED ${state.speed}`,
                        `#SET THROTTLE ${state.throttle}`,
                        `#SET MAP ${state.map}`,
                        `#SET TIMING ${state.timing.toFixed(1)}`
                    ].join("\r") + "\r";
                    serial.write(cmds).catch(() => {});
                } else {
                    syncThrottleTimer = setTimeout(() => {
                        lastThrottleSyncTime = Date.now();
                        const cmds = [
                            `#SET RPM ${state.rpm}`,
                            `#SET SPEED ${state.speed}`,
                            `#SET THROTTLE ${state.throttle}`,
                            `#SET COOLANT ${state.coolant}`,
                            `#SET VOLTAGE ${state.voltage.toFixed(1)}`,
                            `#SET MAP ${state.map}`,
                            `#SET TIMING ${state.timing.toFixed(1)}`
                        ].join("\r") + "\r";
                        serial.write(cmds).catch(() => {});
                    }, 75);
                }
            } else if (changedParam === "ACCEL") {
                const cmds = `#SET RPM ${state.rpm}\r#SET SPEED ${state.speed}\r`;
                serial.write(cmds).catch(() => {});
            } else if (changedParam === "streamProfile") {
                serial.write(`#SET STREAM ${state.streamProfile}\r`).catch(() => {});
            } else if (changedParam === "espNowTx") {
                serial.write(`#SET TX ${state.espNowTx ? "ON" : "OFF"}\r`).catch(() => {});
            } else if (changedParam === "ecoMode") {
                serial.write(`#SET ECO ${state.ecoMode ? "ON" : "OFF"}\r`).catch(() => {});
            } else {
                clearTimeout(syncDebounceTimer);
                syncDebounceTimer = setTimeout(() => {
                    let cmd = "";
                    switch (changedParam) {
                        case "rpm":      cmd = `#SET RPM ${state.rpm}\r`; break;
                        case "speed":    cmd = `#SET SPEED ${state.speed}\r`; break;
                        case "throttle": cmd = `#SET THROTTLE ${state.throttle}\r`; break;
                        case "coolant":  cmd = `#SET COOLANT ${state.coolant}\r`; break;
                        case "voltage":  cmd = `#SET VOLTAGE ${state.voltage.toFixed(1)}\r`; break;
                        case "map":      cmd = `#SET MAP ${state.map}\r`; break;
                        case "timing":   cmd = `#SET TIMING ${state.timing.toFixed(1)}\r`; break;
                        case "mil":      cmd = `#SET MIL ${state.mil ? 1 : 0}\r`; break;
                        case "dtc":      cmd = `#SET DTC ${state.dtc}\r#SET MIL ${state.mil ? 1 : 0}\r`; break;
                    }
                    if (cmd) {
                        serial.write(cmd).catch(() => {});
                    }
                }, 40);
            }
        }
    };

    // Engine Start / Stop
    btnEngineStart.addEventListener("click", () => {
        audio.init();
        sim.toggleEngine();
        if (sim.isEngineRunning) {
            audio.startEngine(sim.state.rpm || 1500);
            appendLog("⚡ Khởi động động cơ: Đang nổ máy cầm chừng (Idle: 1,500 RPM).", "info");
        } else {
            audio.stopEngine();
            appendLog("🛑 Đã tắt máy xe (Engine OFF - Key-ON 12.5V).", "info");
        }
    });

    // Engine Sound Toggle
    chkEngineSound.addEventListener("change", (e) => {
        audio.init();
        audio.setMuted(!e.target.checked);
        soundIcon.textContent = e.target.checked ? "🔊" : "🔇";
        appendLog(`Âm thanh động cơ: ${e.target.checked ? "ĐANG BẬT" : "ĐÃ TẮT"}`, "info");
    });

    // Master Throttle + Spring Return
    let springInterval = null;

    sliderMasterThrottle.addEventListener("input", (e) => {
        if (springInterval) {
            clearInterval(springInterval);
            springInterval = null;
        }
        sim.setMasterThrottle(e.target.value);
    });

    function handleThrottleRelease() {
        if (!chkSpringReturn.checked) return;
        if (springInterval) clearInterval(springInterval);

        springInterval = setInterval(() => {
            let cur = parseInt(sliderMasterThrottle.value, 10);
            if (cur <= 0) {
                clearInterval(springInterval);
                springInterval = null;
                sliderMasterThrottle.value = 0;
                sim.setMasterThrottle(0);
            } else {
                const step = Math.max(3, Math.round(cur * 0.25));
                cur = Math.max(0, cur - step);
                sliderMasterThrottle.value = cur;
                sim.setMasterThrottle(cur);
            }
        }, 30);
    }

    sliderMasterThrottle.addEventListener("mouseup", handleThrottleRelease);
    sliderMasterThrottle.addEventListener("touchend", handleThrottleRelease);
    sliderMasterThrottle.addEventListener("mousedown", () => {
        if (springInterval) {
            clearInterval(springInterval);
            springInterval = null;
        }
    });
    sliderMasterThrottle.addEventListener("touchstart", () => {
        if (springInterval) {
            clearInterval(springInterval);
            springInterval = null;
        }
    });

    // ESP-NOW Config Listeners
    selectStreamProfile.addEventListener("change", (e) => {
        sim.updateParam("streamProfile", e.target.value);
        appendLog(`Đổi định dạng CAN phát qua ESP-NOW: ${e.target.value}`, "info");
    });

    chkEspNowTx.addEventListener("change", (e) => {
        sim.updateParam("espNowTx", e.target.checked);
        appendLog(`Phát sóng ESP-NOW Channel 2: ${e.target.checked ? "BẬT" : "TẮT"}`, "info");
    });

    if (chkEcoMode) {
        chkEcoMode.addEventListener("change", (e) => {
            sim.updateParam("ecoMode", e.target.checked);
            appendLog(`Chế độ tiết kiệm điện (Eco): ${e.target.checked ? "BẬT (2 dBm, giảm nhiệt)" : "TẮT (Turbo 8.5 dBm)"}`, "info");
        });
    }

    // Individual Sliders
    sliderRpm.addEventListener("input", (e) => sim.updateParam("rpm", e.target.value));
    sliderSpeed.addEventListener("input", (e) => sim.updateParam("speed", e.target.value));
    sliderThrottle.addEventListener("input", (e) => sim.updateParam("throttle", e.target.value));
    sliderCoolant.addEventListener("input", (e) => sim.updateParam("coolant", e.target.value));
    sliderVoltage.addEventListener("input", (e) => sim.updateParam("voltage", e.target.value));
    sliderMap.addEventListener("input", (e) => sim.updateParam("map", e.target.value));
    sliderTiming.addEventListener("input", (e) => sim.updateParam("timing", e.target.value));

    chkMil.addEventListener("change", (e) => sim.updateParam("mil", e.target.checked));
    selectDtc.addEventListener("change", (e) => sim.updateParam("dtc", e.target.value));

    // Preset Buttons
    document.querySelectorAll(".btn-preset").forEach((btn) => {
        btn.addEventListener("click", () => {
            const preset = btn.getAttribute("data-preset");
            sim.applyPreset(preset);
            appendLog(`Đã áp dụng kịch bản: ${btn.textContent}`, "info");
        });
    });

    // Terminal Input
    async function sendManualCommand() {
        const text = txtCommand.value.trim();
        if (!text) return;

        appendLog(text, "tx");
        txtCommand.value = "";

        if (serial.isConnected) {
            try {
                await serial.write(text + "\r");
            } catch (err) {
                appendLog(`Lỗi gửi: ${err.message}`, "error");
            }
        } else {
            appendLog("Chưa kết nối cổng Serial ESP32-C3!", "info");
        }
    }

    btnSend.addEventListener("click", sendManualCommand);
    txtCommand.addEventListener("keydown", (e) => {
        if (e.key === "Enter") {
            sendManualCommand();
        }
    });

    btnClearLog.addEventListener("click", () => {
        terminalLog.innerHTML = "";
    });

    // Initial state
    sim.stopEngine();
    appendLog("CAN Reader ESP-NOW Simulator UI sẵn sàng. Kết nối Serial tới ESP32-C3 Super Mini rồi bấm START ENGINE.", "info");
});
