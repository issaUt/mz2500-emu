(() => {
    const connectButton = document.querySelector("#serial-connect");
    const disconnectButton = document.querySelector("#serial-disconnect");
    const status = document.querySelector("#serial-status");
    const supported = window.isSecureContext && "serial" in navigator;
    let port;
    let reader;
    let writer;
    let readTask;
    let writeTask = Promise.resolve();
    let configuring = false;
    let closing = false;
    let reconfigureTask = Promise.resolve();
    let receiving = [];
    let receiveOffset = 0;
    let queuedBytes = 0;
    let generation = 0;
    let modemSignals = 0;
    let signalsRequested = "";
    let requested = { baudRate: 9600, dataBits: 8, parity: "none", stopBits: 1, flowControl: "none" };
    let applied = "";
    const key = options => JSON.stringify(options);
    const show = message => { status.textContent = message; };
    const updateButtons = () => {
        connectButton.disabled = !supported || Boolean(port) || configuring || closing;
        disconnectButton.disabled = !port || configuring || closing;
    };
    const clearReceive = () => { receiving = []; receiveOffset = 0; };

    async function readLoop(activeReader, epoch) {
        try {
            while (generation === epoch) {
                const { value, done } = await activeReader.read();
                if (done) break;
                if (generation !== epoch || !value?.length) continue;
                if (receiving.length - receiveOffset + value.length > 65536)
                    throw new Error("受信バッファがいっぱいです。転送を中止して接続し直してください。");
                if (receiveOffset) {
                    receiving = receiving.slice(receiveOffset);
                    receiveOffset = 0;
                }
                receiving.push(...value);
            }
        } catch (error) {
            if (generation === epoch && !closing) {
                show("受信エラー " + error.message);
                void disconnect(false);
            }
        } finally {
            activeReader.releaseLock();
        }
    }

    async function openStreams(options) {
        await port.open({ ...options, bufferSize: 65536 });
        applied = key(options);
        const epoch = ++generation;
        reader = port.readable.getReader();
        writer = port.writable.getWriter();
        readTask = readLoop(reader, epoch);
        show("接続中 " + options.baudRate + " bps");
    }

    async function closeStreams() {
        ++generation;
        if (reader) {
            await reader.cancel().catch(() => {});
            await readTask;
            reader = undefined;
        }
        await writeTask.catch(() => {});
        if (writer) {
            writer.releaseLock();
            writer = undefined;
        }
        await port.close();
        applied = signalsRequested = "";
        modemSignals = 0;
    }

    async function disconnect(showStatus = true) {
        if (configuring) {
            await reconfigureTask;
        }
        if (!port || closing) return;
        closing = true;
        updateButtons();
        try {
            await closeStreams();
            if (showStatus) show("未接続");
        } catch (error) {
            show("切断エラー " + error.message);
        } finally {
            port = undefined;
            clearReceive();
            queuedBytes = 0;
            closing = false;
            updateButtons();
        }
    }

    async function reconfigure() {
        if (configuring || closing || !port || applied === key(requested)) return;
        configuring = true;
        updateButtons();
        try {
            await closeStreams();
            clearReceive();
            await openStreams({ ...requested });
        } catch (error) {
            show("通信設定エラー " + error.message);
            configuring = false;
            await disconnect(false);
        } finally {
            configuring = false;
            updateButtons();
        }
    }

    async function connect() {
        configuring = true;
        updateButtons();
        try {
            port = await navigator.serial.requestPort();
            clearReceive();
            await openStreams({ ...requested });
        } catch (error) {
            if (port && applied) await closeStreams().catch(() => {});
            port = undefined;
            show(error.name === "NotFoundError" ? "接続をキャンセルしました。" : "接続エラー " + error.message);
        } finally {
            configuring = false;
            updateButtons();
        }
    }
    connectButton.addEventListener("click", () => { reconfigureTask = connect(); });
    disconnectButton.addEventListener("click", () => { void disconnect(); });
    navigator.serial?.addEventListener("disconnect", event => {
        if (event.target === port) void disconnect();
    });
    window.addEventListener("pagehide", () => { void disconnect(); });

    window.webSerial = {
        connected: () => Boolean(port) && !closing,
        generation: () => generation,
        writable: () => Boolean(writer) && !closing && !configuring && queuedBytes < 4096,
        receive() {
            if (configuring || closing || receiveOffset === receiving.length) return -1;
            const value = receiving[receiveOffset++];
            if (receiveOffset === receiving.length) clearReceive();
            return value;
        },
        send(value) {
            if (!writer || closing || configuring) return;
            const activeWriter = writer;
            ++queuedBytes;
            writeTask = writeTask.then(() => activeWriter.write(Uint8Array.of(value)))
                .catch(error => {
                    show("送信エラー " + error.message);
                    // Wait until this write completes before releasing the stream lock.
                    setTimeout(() => { void disconnect(false); }, 0);
                }).finally(() => { --queuedBytes; });
        },
        clearReceive,
        signals: () => modemSignals,
        configure(baud, bits, parity, stops, flow, rts, dtr) {
            if (stops === 2) {
                if (port) show("ストップビット1.5はこのブラウザでは使用できません。");
                return false;
            }
            requested = {
                baudRate: baud, dataBits: bits, parity: ["none", "odd", "even"][parity],
                stopBits: stops === 3 ? 2 : 1, flowControl: flow ? "hardware" : "none",
            };
            if (!port || closing || configuring) return false;
            if (applied !== key(requested)) {
                reconfigureTask = reconfigure();
                return false;
            }
            const signalKey = String(rts) + ":" + String(dtr);
            if (signalsRequested !== signalKey) {
                signalsRequested = signalKey;
                const active = port;
                void active.setSignals({ requestToSend: Boolean(rts), dataTerminalReady: Boolean(dtr) })
                    .catch(() => {});
                void active.getSignals().then(signals => {
                    if (port === active) modemSignals =
                        (signals.dataCarrierDetect ? 1 : 0) | (signals.clearToSend ? 2 : 0);
                }).catch(() => {});
            }
            return true;
        },
        disconnect,
    };
    show(supported ? "未接続" : "Web Serial対応のPC版Chromeで使用できます。");
    updateButtons();
})();
