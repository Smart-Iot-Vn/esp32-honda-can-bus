/**
 * EngineAudio - Web Audio API Procedural Synthesizer for 4-Stroke Motorcycle Engine (Honda SH350i)
 */
class EngineAudio {
    constructor() {
        this.ctx = null;
        this.isInitialized = false;
        this.isEnabled = true;
        this.volume = 0.55;

        this.masterGain = null;
        this.compressor = null;
        this.distortion = null;
        this.filterLowpass = null;
        this.filterBandpass = null;

        this.oscPulse = null;
        this.oscExhaust = null;
        this.oscMechanical = null;
        this.gainPulse = null;
        this.gainExhaust = null;
        this.gainMechanical = null;

        this.noiseNode = null;
        this.noiseFilter = null;
        this.noiseGain = null;

        this.isStarting = false;
        this.lastRevCutTime = 0;

        this.isEngineRunning = false;
        this.currentRpm = 0;
        this.currentThrottle = 0;
    }

    init() {
        if (this.isInitialized) {
            if (this.ctx && this.ctx.state === "suspended") {
                this.ctx.resume();
            }
            return;
        }

        try {
            const AudioContextClass = window.AudioContext || window.webkitAudioContext;
            if (!AudioContextClass) {
                return;
            }

            this.ctx = new AudioContextClass();

            this.compressor = this.ctx.createDynamicsCompressor();
            this.compressor.threshold.setValueAtTime(-12, this.ctx.currentTime);
            this.compressor.knee.setValueAtTime(8, this.ctx.currentTime);
            this.compressor.ratio.setValueAtTime(12, this.ctx.currentTime);
            this.compressor.attack.setValueAtTime(0.003, this.ctx.currentTime);
            this.compressor.release.setValueAtTime(0.15, this.ctx.currentTime);
            this.compressor.connect(this.ctx.destination);

            this.masterGain = this.ctx.createGain();
            this.masterGain.gain.setValueAtTime(this.isEnabled ? this.volume : 0, this.ctx.currentTime);
            this.masterGain.connect(this.compressor);

            this.distortion = this.ctx.createWaveShaper();
            this.distortion.curve = this._makeDistortionCurve(18);
            this.distortion.oversample = "2x";

            this.filterLowpass = this.ctx.createBiquadFilter();
            this.filterLowpass.type = "lowpass";
            this.filterLowpass.frequency.setValueAtTime(260, this.ctx.currentTime);
            this.filterLowpass.Q.setValueAtTime(3.0, this.ctx.currentTime);

            this.filterBandpass = this.ctx.createBiquadFilter();
            this.filterBandpass.type = "bandpass";
            this.filterBandpass.frequency.setValueAtTime(280, this.ctx.currentTime);
            this.filterBandpass.Q.setValueAtTime(1.8, this.ctx.currentTime);

            this.distortion.connect(this.filterLowpass);
            this.filterLowpass.connect(this.masterGain);

            this._setupOscillators();
            this._setupIntakeNoise();

            this.isInitialized = true;
        } catch (e) {
            console.error("[EngineAudio] Init failed:", e);
        }
    }

    _makeDistortionCurve(amount = 20) {
        const k = amount;
        const nSamples = 44100;
        const curve = new Float32Array(nSamples);
        const deg = Math.PI / 180;
        for (let i = 0; i < nSamples; ++i) {
            const x = (i * 2) / nSamples - 1;
            curve[i] = ((3 + k) * x * 20 * deg) / (Math.PI + k * Math.abs(x));
        }
        return curve;
    }

    _setupOscillators() {
        const now = this.ctx.currentTime;

        this.oscPulse = this.ctx.createOscillator();
        this.oscPulse.type = "sawtooth";
        this.oscPulse.frequency.setValueAtTime(25, now);
        this.gainPulse = this.ctx.createGain();
        this.gainPulse.gain.setValueAtTime(0, now);
        this.oscPulse.connect(this.gainPulse);
        this.gainPulse.connect(this.distortion);
        this.oscPulse.start(now);

        this.oscExhaust = this.ctx.createOscillator();
        this.oscExhaust.type = "triangle";
        this.oscExhaust.frequency.setValueAtTime(50, now);
        this.gainExhaust = this.ctx.createGain();
        this.gainExhaust.gain.setValueAtTime(0, now);
        this.oscExhaust.connect(this.gainExhaust);
        this.gainExhaust.connect(this.filterLowpass);
        this.oscExhaust.start(now);

        this.oscMechanical = this.ctx.createOscillator();
        this.oscMechanical.type = "square";
        this.oscMechanical.frequency.setValueAtTime(80, now);
        this.gainMechanical = this.ctx.createGain();
        this.gainMechanical.gain.setValueAtTime(0, now);
        this.oscMechanical.connect(this.gainMechanical);
        this.gainMechanical.connect(this.filterBandpass);
        this.filterBandpass.connect(this.masterGain);
        this.oscMechanical.start(now);
    }

    _setupIntakeNoise() {
        const now = this.ctx.currentTime;
        const bufferSize = this.ctx.sampleRate * 2;
        const buffer = this.ctx.createBuffer(1, bufferSize, this.ctx.sampleRate);
        const data = buffer.getChannelData(0);

        let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (let i = 0; i < bufferSize; i++) {
            const white = Math.random() * 2 - 1;
            b0 = 0.99886 * b0 + white * 0.0555179;
            b1 = 0.99332 * b1 + white * 0.0750759;
            b2 = 0.96900 * b2 + white * 0.1538520;
            b3 = 0.86650 * b3 + white * 0.3104856;
            b4 = 0.55000 * b4 + white * 0.5329522;
            b5 = -0.7616 * b5 - white * 0.0168980;
            data[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.08;
            b6 = white * 0.115926;
        }

        this.noiseNode = this.ctx.createBufferSource();
        this.noiseNode.buffer = buffer;
        this.noiseNode.loop = true;

        this.noiseFilter = this.ctx.createBiquadFilter();
        this.noiseFilter.type = "bandpass";
        this.noiseFilter.frequency.setValueAtTime(450, now);
        this.noiseFilter.Q.setValueAtTime(2.0, now);

        this.noiseGain = this.ctx.createGain();
        this.noiseGain.gain.setValueAtTime(0, now);

        this.noiseNode.connect(this.noiseFilter);
        this.noiseFilter.connect(this.noiseGain);
        this.noiseGain.connect(this.masterGain);
        this.noiseNode.start(now);
    }

    playCrankingSound(onComplete) {
        this.init();
        if (!this.ctx || !this.isEnabled) {
            if (onComplete) onComplete();
            return;
        }

        this.isStarting = true;
        const now = this.ctx.currentTime;
        const crankDuration = 0.42;

        const starterOsc = this.ctx.createOscillator();
        starterOsc.type = "sawtooth";
        starterOsc.frequency.setValueAtTime(170, now);
        starterOsc.frequency.linearRampToValueAtTime(235, now + crankDuration);

        const chugLfo = this.ctx.createOscillator();
        chugLfo.type = "square";
        chugLfo.frequency.setValueAtTime(7.5, now);

        const lfoGain = this.ctx.createGain();
        lfoGain.gain.setValueAtTime(0.4, now);
        chugLfo.connect(lfoGain);

        const starterGain = this.ctx.createGain();
        starterGain.gain.setValueAtTime(0.35, now);
        lfoGain.connect(starterGain.gain);

        starterOsc.connect(starterGain);
        starterGain.connect(this.masterGain);

        chugLfo.start(now);
        starterOsc.start(now);

        setTimeout(() => {
            try {
                const stopNow = this.ctx.currentTime;
                starterGain.gain.linearRampToValueAtTime(0, stopNow + 0.05);
                setTimeout(() => {
                    starterOsc.stop();
                    chugLfo.stop();
                    starterOsc.disconnect();
                    chugLfo.disconnect();
                    this.isStarting = false;
                    if (onComplete) onComplete();
                }, 60);
            } catch (e) {
                this.isStarting = false;
                if (onComplete) onComplete();
            }
        }, crankDuration * 1000);
    }

    startEngine(rpm = 1500) {
        this.init();
        if (!this.ctx) return;

        this.playCrankingSound(() => {
            this.isEngineRunning = true;
            this.currentRpm = rpm;
            this.update(rpm, 0, true);

            const now = this.ctx.currentTime;
            if (this.gainPulse) {
                this.gainPulse.gain.cancelScheduledValues(now);
                this.gainPulse.gain.setValueAtTime(0.01, now);
                this.gainPulse.gain.linearRampToValueAtTime(0.42, now + 0.08);
                this.gainPulse.gain.exponentialRampToValueAtTime(0.32, now + 0.35);
            }
            if (this.gainExhaust) {
                this.gainExhaust.gain.cancelScheduledValues(now);
                this.gainExhaust.gain.setValueAtTime(0.01, now);
                this.gainExhaust.gain.linearRampToValueAtTime(0.35, now + 0.08);
                this.gainExhaust.gain.exponentialRampToValueAtTime(0.24, now + 0.35);
            }
        });
    }

    stopEngine() {
        if (!this.isInitialized || !this.ctx) return;
        this.isEngineRunning = false;

        const now = this.ctx.currentTime;
        const fadeTime = 0.45;

        if (this.oscPulse) {
            this.oscPulse.frequency.cancelScheduledValues(now);
            this.oscPulse.frequency.exponentialRampToValueAtTime(10, now + fadeTime);
        }
        if (this.oscExhaust) {
            this.oscExhaust.frequency.cancelScheduledValues(now);
            this.oscExhaust.frequency.exponentialRampToValueAtTime(12, now + fadeTime);
        }
        if (this.filterLowpass) {
            this.filterLowpass.frequency.cancelScheduledValues(now);
            this.filterLowpass.frequency.exponentialRampToValueAtTime(80, now + fadeTime);
        }
        if (this.gainPulse) {
            this.gainPulse.gain.cancelScheduledValues(now);
            this.gainPulse.gain.linearRampToValueAtTime(0, now + fadeTime);
        }
        if (this.gainExhaust) {
            this.gainExhaust.gain.cancelScheduledValues(now);
            this.gainExhaust.gain.linearRampToValueAtTime(0, now + fadeTime);
        }
        if (this.gainMechanical) {
            this.gainMechanical.gain.cancelScheduledValues(now);
            this.gainMechanical.gain.linearRampToValueAtTime(0, now + fadeTime);
        }
        if (this.noiseGain) {
            this.noiseGain.gain.cancelScheduledValues(now);
            this.noiseGain.gain.linearRampToValueAtTime(0, now + fadeTime);
        }
    }

    update(rpm, throttle = 0, isRunning = true) {
        if (!this.isInitialized || !this.ctx) return;
        if (!isRunning || this.isStarting) return;

        this.currentRpm = rpm;
        this.currentThrottle = throttle;
        const now = this.ctx.currentTime;

        const f0 = Math.max(12, rpm / 60);
        this.oscPulse.frequency.setTargetAtTime(f0, now, 0.04);
        this.oscExhaust.frequency.setTargetAtTime(f0 * 1.5, now, 0.04);
        this.oscMechanical.frequency.setTargetAtTime(f0 * 3.5 + 1.2, now, 0.05);

        const throttleRatio = Math.max(0, Math.min(1, throttle / 100));
        const rpmRatio = Math.max(0, Math.min(1, rpm / 10500));

        const baseCutoff = 220 + rpmRatio * 1050 + throttleRatio * 450;
        this.filterLowpass.frequency.setTargetAtTime(baseCutoff, now, 0.05);

        const bandpassFreq = 260 + rpmRatio * 480 + throttleRatio * 200;
        this.filterBandpass.frequency.setTargetAtTime(bandpassFreq, now, 0.05);

        const pulseVol = 0.22 + rpmRatio * 0.28 + throttleRatio * 0.18;
        this.gainPulse.gain.setTargetAtTime(pulseVol, now, 0.04);

        const exhaustVol = (0.28 - rpmRatio * 0.12) + throttleRatio * 0.14;
        this.gainExhaust.gain.setTargetAtTime(Math.max(0.12, exhaustVol), now, 0.04);

        const mechVol = 0.05 + rpmRatio * 0.08;
        this.gainMechanical.gain.setTargetAtTime(mechVol, now, 0.05);

        const noiseFreq = 380 + throttleRatio * 520;
        this.noiseFilter.frequency.setTargetAtTime(noiseFreq, now, 0.06);
        const intakeVol = Math.pow(throttleRatio, 1.4) * 0.24 + (rpmRatio * 0.05);
        this.noiseGain.gain.setTargetAtTime(intakeVol, now, 0.05);

        if (rpm >= 9800) {
            const timeSinceCut = Date.now() - this.lastRevCutTime;
            if (timeSinceCut > 65) {
                this.lastRevCutTime = Date.now();
                this.gainPulse.gain.setValueAtTime(0.04, now);
                this.gainPulse.gain.setValueAtTime(pulseVol * 1.3, now + 0.028);
            }
        }
    }

    setMuted(isMuted) {
        this.isEnabled = !isMuted;
        if (this.masterGain && this.ctx) {
            const now = this.ctx.currentTime;
            this.masterGain.gain.setTargetAtTime(this.isEnabled ? this.volume : 0, now, 0.05);
        }
    }

    setVolume(vol) {
        this.volume = Math.max(0, Math.min(1, vol));
        if (this.masterGain && this.ctx && this.isEnabled) {
            this.masterGain.gain.setTargetAtTime(this.volume, this.ctx.currentTime, 0.05);
        }
    }
}

window.EngineAudio = EngineAudio;
