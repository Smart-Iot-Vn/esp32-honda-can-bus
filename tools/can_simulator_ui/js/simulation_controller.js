/**
 * SimulationController - Manages Honda SH350i vehicle dynamics & ESP-NOW CAN stream settings
 */
class SimulationController {
    constructor() {
        this.isEngineRunning = false;
        this.state = {
            rpm: 0,
            speed: 0,
            throttle: 0.0,
            coolant: 45,
            voltage: 12.5,
            engineLoad: 0,
            map: 101,
            timing: 0.0,
            iat: 37,
            stft: 0.0,
            injectorRaw: 0,
            milDist: 12,
            mil: false,
            dtc: "NONE",
            streamProfile: "HONDA_UDS",
            espNowTx: true,
            ecoMode: true
        };

        this.onStateChange = null;
        this._accelTimer = null;
    }

    toggleEngine() {
        if (this.isEngineRunning) {
            this.stopEngine();
        } else {
            this.startEngine();
        }
    }

    startEngine() {
        this.isEngineRunning = true;
        this.state.rpm = 1500;
        this.state.speed = 0;
        this.state.throttle = 9.8;
        this.state.engineLoad = 18;
        this.state.voltage = 14.2;
        this.state.coolant = 105;
        this.state.map = 45;
        this.state.timing = 9.5;
        this.state.iat = 37;
        this.state.stft = 0.0;
        this._updateDerived();

        if (this.onStateChange) {
            this.onStateChange(this.state, "ALL");
        }
    }

    stopEngine() {
        if (this._accelTimer) {
            clearInterval(this._accelTimer);
            this._accelTimer = null;
        }

        this.isEngineRunning = false;
        this.state.rpm = 0;
        this.state.speed = 0;
        this.state.throttle = 0.0;
        this.state.engineLoad = 0;
        this.state.voltage = 12.5;
        this.state.map = 101;
        this.state.timing = 0.0;
        this.state.stft = 0.0;
        this.state.injectorRaw = 0;

        if (this.onStateChange) {
            this.onStateChange(this.state, "ALL");
        }
    }

    _updateDerived() {
        if (this.state.rpm <= 0) {
            this.state.engineLoad = 0;
            this.state.injectorRaw = 0;
            return;
        }
        this.state.engineLoad = Math.min(100, Math.round((this.state.rpm / 11000) * 50 + this.state.throttle * 0.5));
        this.state.injectorRaw = Math.min(65000, Math.round(1900 + this.state.rpm * 0.45 + this.state.throttle * 55));
    }

    updateParam(param, value, emit = true) {
        if (param === "rpm") {
            this.state.rpm = parseInt(value, 10) || 0;
            this.isEngineRunning = this.state.rpm > 0;
            this._updateDerived();
        } else if (param === "speed") {
            this.state.speed = parseInt(value, 10) || 0;
        } else if (param === "throttle") {
            this.state.throttle = parseFloat(value) || 0;
            this._updateDerived();
        } else if (param === "coolant") {
            this.state.coolant = parseInt(value, 10) || 0;
        } else if (param === "voltage") {
            this.state.voltage = parseFloat(value) || 0;
        } else if (param === "map") {
            this.state.map = parseInt(value, 10) || 0;
        } else if (param === "timing") {
            this.state.timing = parseFloat(value) || 0;
        } else if (param === "iat") {
            this.state.iat = parseInt(value, 10) || 0;
        } else if (param === "stft") {
            this.state.stft = parseFloat(value) || 0;
        } else if (param === "mil") {
            this.state.mil = Boolean(value);
        } else if (param === "dtc") {
            this.state.dtc = value;
            if (value !== "NONE") {
                this.state.mil = true;
                this.state.milDist = 12;
            }
        } else if (param === "streamProfile") {
            this.state.streamProfile = value;
        } else if (param === "espNowTx") {
            this.state.espNowTx = Boolean(value);
        } else if (param === "ecoMode") {
            this.state.ecoMode = Boolean(value);
        }

        if (emit && this.onStateChange) {
            this.onStateChange(this.state, param);
        }
    }

    setMasterThrottle(percent) {
        if (!this.isEngineRunning) {
            this.state.throttle = 0;
            this.state.rpm = 0;
            this.state.speed = 0;
            this.state.injectorRaw = 0;
            if (this.onStateChange) this.onStateChange(this.state, "ALL");
            return;
        }

        if (this._accelTimer) {
            clearInterval(this._accelTimer);
            this._accelTimer = null;
        }

        const t = Math.max(0, Math.min(100, parseInt(percent, 10) || 0));

        if (t === 0) {
            this.state.rpm = 1500;
            this.state.speed = 0;
            this.state.throttle = 9.8;
            this.state.engineLoad = 18;
            this.state.voltage = 14.2;
            this.state.coolant = 105;
            this.state.map = 45;
            this.state.timing = 9.5;
            this.state.stft = 0.0;
        } else if (t <= 15) {
            this.state.rpm = Math.round(1500 + t * 90);
            this.state.speed = Math.round(t * 1.5);
            this.state.throttle = parseFloat((9.8 + t * 0.9).toFixed(1));
            this.state.engineLoad = Math.round(18 + t * 1.2);
            this.state.voltage = 14.2;
            this.state.coolant = 105;
            this.state.map = Math.round(45 + t * 2.26);
            this.state.timing = parseFloat((9.5 + t * 0.5).toFixed(1));
            this.state.stft = -0.8;
        } else if (t <= 50) {
            this.state.rpm = Math.round(2850 + (t - 15) * 80);
            this.state.speed = Math.round(22 + (t - 15) * 1.5);
            this.state.throttle = parseFloat((23.3 + (t - 15) * 0.9).toFixed(1));
            this.state.engineLoad = Math.round(36 + (t - 15) * 0.9);
            this.state.voltage = 14.2;
            this.state.coolant = 105;
            this.state.map = Math.round(79 + (t - 15) * 0.35);
            this.state.timing = parseFloat((17.0 + (t - 15) * 0.35).toFixed(1));
            this.state.stft = 0.0;
        } else if (t <= 85) {
            this.state.rpm = Math.round(5650 + (t - 50) * 75);
            this.state.speed = Math.round(75 + (t - 50) * 1.4);
            this.state.throttle = parseFloat((54.8 + (t - 50) * 0.9).toFixed(1));
            this.state.engineLoad = Math.round(68 + (t - 50) * 0.7);
            this.state.voltage = 14.3;
            this.state.coolant = 106;
            this.state.map = Math.round(91 + (t - 50) * 0.15);
            this.state.timing = parseFloat((29.0 + (t - 50) * 0.15).toFixed(1));
            this.state.stft = 1.2;
        } else {
            this.state.rpm = Math.round(8275 + (t - 85) * 68);
            this.state.speed = Math.round(124 + (t - 85) * 1.6);
            this.state.throttle = parseFloat((86.3 + (t - 85) * 0.91).toFixed(1));
            this.state.engineLoad = Math.min(100, Math.round(92 + (t - 85) * 0.5));
            this.state.voltage = 14.4;
            this.state.coolant = 108;
            this.state.map = Math.min(99, Math.round(96 + (t - 85) * 0.2));
            this.state.timing = 34.5;
            this.state.stft = 2.0;
        }

        this._updateDerived();

        if (this.onStateChange) {
            this.onStateChange(this.state, "THROTTLE_AUTO");
        }
    }

    applyPreset(presetName, emit = true) {
        if (this._accelTimer) {
            clearInterval(this._accelTimer);
            this._accelTimer = null;
        }

        switch (presetName) {
            case "stop":
            case "stopped":
                this.stopEngine();
                return;

            case "idle":
                this.isEngineRunning = true;
                this.state.rpm = 1500;
                this.state.speed = 0;
                this.state.throttle = 9.8;
                this.state.coolant = 105;
                this.state.voltage = 14.2;
                this.state.map = 45;
                this.state.timing = 9.5;
                this.state.stft = 0.0;
                this.state.mil = false;
                this.state.dtc = "NONE";
                this._updateDerived();
                if (emit && this.onStateChange) this.onStateChange(this.state, "ALL");
                break;

            case "cruise":
                this.isEngineRunning = true;
                this.state.rpm = 5000;
                this.state.speed = 60;
                this.state.throttle = 30.0;
                this.state.coolant = 105;
                this.state.voltage = 14.2;
                this.state.map = 82;
                this.state.timing = 22.0;
                this.state.stft = 0.0;
                this.state.mil = false;
                this.state.dtc = "NONE";
                this._updateDerived();
                if (emit && this.onStateChange) this.onStateChange(this.state, "ALL");
                break;

            case "accel": {
                this.isEngineRunning = true;
                let currentRpm = 1800;
                let currentSpeed = 0;
                const currentThrottle = 85.0;

                this.state.throttle = currentThrottle;
                this.state.voltage = 14.3;
                this.state.rpm = currentRpm;
                this.state.speed = currentSpeed;
                this.state.map = 94;
                this.state.timing = 28.5;
                this.state.stft = 1.5;
                this._updateDerived();
                if (emit && this.onStateChange) this.onStateChange(this.state, "ALL");

                this._accelTimer = setInterval(() => {
                    currentRpm += 350;
                    currentSpeed += 4;

                    if (currentRpm >= 8800) {
                        currentRpm = 8800;
                        currentSpeed = 110;
                        clearInterval(this._accelTimer);
                        this._accelTimer = null;
                    }

                    this.state.rpm = currentRpm;
                    this.state.speed = currentSpeed;
                    this._updateDerived();
                    if (this.onStateChange) this.onStateChange(this.state, "ACCEL");
                }, 100);
                break;
            }

            case "fault":
                if (!this.isEngineRunning) {
                    this.isEngineRunning = true;
                    this.state.rpm = 1500;
                    this.state.speed = 0;
                    this.state.throttle = 9.8;
                    this.state.voltage = 14.1;
                }
                this.state.mil = true;
                this.state.coolant = 118;
                this.state.dtc = "P0115";
                this.state.milDist = 12;
                this.state.map = 50;
                this.state.timing = 8.5;
                this._updateDerived();
                if (emit && this.onStateChange) this.onStateChange(this.state, "ALL");
                break;
        }
    }
}

window.SimulationController = SimulationController;
