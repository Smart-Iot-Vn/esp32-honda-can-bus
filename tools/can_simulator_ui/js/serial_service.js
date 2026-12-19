/**
 * SerialService - Manages Web Serial API communication for ESP32-C3 Super Mini
 */
class SerialService {
    constructor() {
        this.port = null;
        this.reader = null;
        this.writer = null;
        this.isConnected = false;
        this._writePromise = Promise.resolve();

        this.onConnect = null;
        this.onDisconnect = null;
        this.onDataReceived = null;
        this.onError = null;

        this._rxBuffer = "";
        this._isReading = false;
        this._disconnectListener = this._handleHardwareDisconnect.bind(this);
    }

    static isSupported() {
        return "serial" in navigator;
    }

    async connect(baudRate = 115200) {
        if (!SerialService.isSupported()) {
            throw new Error("Trình duyệt không hỗ trợ Web Serial API. Vui lòng dùng Chrome hoặc Edge.");
        }

        try {
            this.port = await navigator.serial.requestPort();
            await this.port.open({
                baudRate: parseInt(baudRate, 10),
                bufferSize: 8192
            });

            // Giữ DTR=true, RTS=false để Windows USB CDC trên ESP32-C3 truyền nhận ổn định không bị reset
            if (typeof this.port.setSignals === "function") {
                await this.port.setSignals({ dataTerminalReady: true, requestToSend: false }).catch(() => {});
            }

            this.isConnected = true;
            if (this.onConnect) this.onConnect(this.port);

            navigator.serial.addEventListener("disconnect", this._disconnectListener);
            this._startReadLoop();
        } catch (err) {
            this.isConnected = false;
            this._writePromise = Promise.resolve();
            if (this.onError) this.onError(err);
            throw err;
        }
    }

    async disconnect() {
        if (!this.port) return;

        this.isConnected = false;
        this._writePromise = Promise.resolve();
        navigator.serial.removeEventListener("disconnect", this._disconnectListener);

        try {
            if (this.reader) {
                await this.reader.cancel().catch(() => {});
                try { this.reader.releaseLock(); } catch (e) {}
                this.reader = null;
            }

            if (this.writer) {
                try { this.writer.releaseLock(); } catch (e) {}
                this.writer = null;
            }

            await this.port.close().catch(() => {});
        } catch (err) {
            console.warn("Lỗi khi đóng cổng Serial:", err);
        } finally {
            this.port = null;
            if (this.onDisconnect) this.onDisconnect();
        }
    }

    async write(text) {
        if (!this.port || !this.port.writable) {
            throw new Error("Cổng Serial chưa sẵn sàng để ghi.");
        }

        this._writePromise = this._writePromise.then(async () => {
            if (!this.port || !this.port.writable) return;
            const encoder = new TextEncoder();
            const data = encoder.encode(text);
            const writer = this.port.writable.getWriter();
            try {
                await writer.write(data);
            } finally {
                writer.releaseLock();
            }
        }).catch((err) => {
            console.warn("Lỗi ghi Serial:", err);
        });

        return this._writePromise;
    }

    async _startReadLoop() {
        if (this._isReading) return;
        this._isReading = true;

        const decoder = new TextDecoder("utf-8", { fatal: false });

        while (this.port && this.port.readable && this.isConnected) {
            try {
                this.reader = this.port.readable.getReader();

                while (true) {
                    const { value, done } = await this.reader.read();
                    if (done) {
                        break;
                    }
                    if (value && value.length > 0) {
                        const chunk = decoder.decode(value, { stream: true });
                        this._processIncomingChunk(chunk);
                    }
                }
            } catch (err) {
                const isTransientError = err.name === "FramingError" ||
                                         err.name === "BufferOverrunError" ||
                                         err.name === "ParityError" ||
                                         (err.message && err.message.toLowerCase().includes("framing"));

                if (isTransientError && this.isConnected) {
                    await new Promise((r) => setTimeout(r, 30));
                    continue;
                }

                if (this.isConnected && this.onError) {
                    this.onError(err);
                }
                break;
            } finally {
                if (this.reader) {
                    try { this.reader.releaseLock(); } catch (e) {}
                    this.reader = null;
                }
            }
        }

        this._isReading = false;
    }

    _processIncomingChunk(chunk) {
        this._rxBuffer += chunk;

        while (this._rxBuffer.length > 0) {
            const newlineIdx = this._rxBuffer.search(/[\r\n]/);
            if (newlineIdx === -1) {
                break;
            }

            const line = this._rxBuffer.substring(0, newlineIdx);
            let skipCount = 1;
            if (newlineIdx + 1 < this._rxBuffer.length) {
                const c1 = this._rxBuffer[newlineIdx];
                const c2 = this._rxBuffer[newlineIdx + 1];
                if ((c1 === "\r" && c2 === "\n") || (c1 === "\n" && c2 === "\r")) {
                    skipCount = 2;
                }
            }
            this._rxBuffer = this._rxBuffer.substring(newlineIdx + skipCount);

            if (line.trim().length > 0 && this.onDataReceived) {
                this.onDataReceived(line);
            }
        }
    }

    _handleHardwareDisconnect(event) {
        if (event.port === this.port) {
            this.disconnect();
        }
    }
}

window.SerialService = SerialService;
