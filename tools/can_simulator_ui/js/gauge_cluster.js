/**
 * GaugeCluster - High performance HTML5 Canvas rendering for motorcycle dashboard gauges
 */
class GaugeCluster {
    constructor() {
        this.rpmCanvas = document.getElementById("rpmGaugeCanvas");
        this.speedCanvas = document.getElementById("speedGaugeCanvas");

        this.rpmCtx = this.rpmCanvas ? this.rpmCanvas.getContext("2d") : null;
        this.speedCtx = this.speedCanvas ? this.speedCanvas.getContext("2d") : null;

        this.currentRpm = 0;
        this.targetRpm = 0;
        this.maxRpm = 11000;
        this.redlineRpm = 8500;

        this.currentSpeed = 0;
        this.targetSpeed = 0;
        this.maxSpeed = 180;

        this._initHighDpi(this.rpmCanvas, this.rpmCtx);
        this._initHighDpi(this.speedCanvas, this.speedCtx);

        this._animate = this._animate.bind(this);
        requestAnimationFrame(this._animate);
    }

    _initHighDpi(canvas, ctx) {
        if (!canvas || !ctx) return;
        const dpr = window.devicePixelRatio || 1;
        const rect = canvas.getBoundingClientRect();
        canvas.width = (rect.width || 300) * dpr;
        canvas.height = (rect.height || 300) * dpr;
        ctx.scale(dpr, dpr);
    }

    setRpm(rpm) {
        this.targetRpm = Math.max(0, Math.min(this.maxRpm, rpm));
    }

    setSpeed(speed) {
        this.targetSpeed = Math.max(0, Math.min(this.maxSpeed, speed));
    }

    _animate() {
        const lerpFactor = 0.15;
        this.currentRpm += (this.targetRpm - this.currentRpm) * lerpFactor;
        this.currentSpeed += (this.targetSpeed - this.currentSpeed) * lerpFactor;

        this._renderRpmGauge();
        this._renderSpeedGauge();

        requestAnimationFrame(this._animate);
    }

    _renderRpmGauge() {
        if (!this.rpmCtx) return;
        const ctx = this.rpmCtx;
        const w = 300;
        const h = 300;
        const cx = w / 2;
        const cy = h / 2;
        const radius = 115;

        ctx.clearRect(0, 0, w, h);

        const startAngle = 0.75 * Math.PI;
        const endAngle = 2.25 * Math.PI;
        const totalAngle = endAngle - startAngle;

        ctx.beginPath();
        ctx.arc(cx, cy, radius, startAngle, endAngle);
        ctx.strokeStyle = "rgba(255, 255, 255, 0.08)";
        ctx.lineWidth = 14;
        ctx.lineCap = "round";
        ctx.stroke();

        const redlineStartAngle = startAngle + (this.redlineRpm / this.maxRpm) * totalAngle;
        ctx.beginPath();
        ctx.arc(cx, cy, radius, redlineStartAngle, endAngle);
        ctx.strokeStyle = "rgba(255, 51, 68, 0.4)";
        ctx.lineWidth = 14;
        ctx.stroke();

        const activeRatio = this.currentRpm / this.maxRpm;
        const activeAngle = startAngle + activeRatio * totalAngle;
        ctx.beginPath();
        ctx.arc(cx, cy, radius, startAngle, activeAngle);
        ctx.strokeStyle = this.currentRpm >= this.redlineRpm ? "#ff3344" : "#00d2ff";
        ctx.lineWidth = 14;
        ctx.lineCap = "round";
        ctx.stroke();

        const steps = 11;
        for (let i = 0; i <= steps; i++) {
            const angle = startAngle + (i / steps) * totalAngle;
            const isRed = (i * 1000) >= this.redlineRpm;
            const innerR = radius - 18;
            const outerR = radius - 8;

            const x1 = cx + Math.cos(angle) * innerR;
            const y1 = cy + Math.sin(angle) * innerR;
            const x2 = cx + Math.cos(angle) * outerR;
            const y2 = cy + Math.sin(angle) * outerR;

            ctx.beginPath();
            ctx.moveTo(x1, y1);
            ctx.lineTo(x2, y2);
            ctx.strokeStyle = isRed ? "#ff3344" : "rgba(255, 255, 255, 0.4)";
            ctx.lineWidth = i % 2 === 0 ? 3 : 1.5;
            ctx.stroke();

            if (i % 2 === 0) {
                const textR = radius - 30;
                const tx = cx + Math.cos(angle) * textR;
                const ty = cy + Math.sin(angle) * textR;
                ctx.fillStyle = isRed ? "#ff3344" : "#8b949e";
                ctx.font = "bold 12px sans-serif";
                ctx.textAlign = "center";
                ctx.textBaseline = "middle";
                ctx.fillText(i.toString(), tx, ty);
            }
        }
    }

    _renderSpeedGauge() {
        if (!this.speedCtx) return;
        const ctx = this.speedCtx;
        const w = 300;
        const h = 300;
        const cx = w / 2;
        const cy = h / 2;
        const radius = 115;

        ctx.clearRect(0, 0, w, h);

        const startAngle = 0.75 * Math.PI;
        const endAngle = 2.25 * Math.PI;
        const totalAngle = endAngle - startAngle;

        ctx.beginPath();
        ctx.arc(cx, cy, radius, startAngle, endAngle);
        ctx.strokeStyle = "rgba(255, 255, 255, 0.08)";
        ctx.lineWidth = 14;
        ctx.lineCap = "round";
        ctx.stroke();

        const activeRatio = this.currentSpeed / this.maxSpeed;
        const activeAngle = startAngle + activeRatio * totalAngle;
        ctx.beginPath();
        ctx.arc(cx, cy, radius, startAngle, activeAngle);
        ctx.strokeStyle = "#00ff88";
        ctx.lineWidth = 14;
        ctx.lineCap = "round";
        ctx.stroke();

        const steps = 9;
        for (let i = 0; i <= steps; i++) {
            const angle = startAngle + (i / steps) * totalAngle;
            const innerR = radius - 18;
            const outerR = radius - 8;

            const x1 = cx + Math.cos(angle) * innerR;
            const y1 = cy + Math.sin(angle) * innerR;
            const x2 = cx + Math.cos(angle) * outerR;
            const y2 = cy + Math.sin(angle) * outerR;

            ctx.beginPath();
            ctx.moveTo(x1, y1);
            ctx.lineTo(x2, y2);
            ctx.strokeStyle = "rgba(255, 255, 255, 0.4)";
            ctx.lineWidth = 2.5;
            ctx.stroke();

            const textR = radius - 30;
            const tx = cx + Math.cos(angle) * textR;
            const ty = cy + Math.sin(angle) * textR;
            ctx.fillStyle = "#8b949e";
            ctx.font = "bold 11px sans-serif";
            ctx.textAlign = "center";
            ctx.textBaseline = "middle";
            ctx.fillText((i * 20).toString(), tx, ty);
        }
    }
}

window.GaugeCluster = GaugeCluster;
