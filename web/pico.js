(() => {
    const folderButton = document.querySelector("#pico-folder");
    const midiButton = document.querySelector("#pico-midi");
    const folderStatus = document.querySelector("#pico-folder-status");
    const midiStatus = document.querySelector("#pico-midi-status");
    const folderMode = document.querySelector("#pico-folder-mode");
    const folderClear = document.querySelector("#pico-folder-clear");
    const midiClear = document.querySelector("#pico-midi-clear");
    const emmExpansion = document.querySelector("#emm-expansion");
    const folderSupported = typeof window.showDirectoryPicker === "function";
    const midiSupported = typeof navigator.requestMIDIAccess === "function";
    let folder;
    let folderWritable = false;
    let midi;
    let outputs = [];
    let output;
    let setupLocked = false;
    let configuring = false;
    let shareDrive = "";
    function showRunningStatus() {
        const share = folder ? folder.name : "未接続";
        const sound = midi ? `${outputs.filter(port => port.state === "connected").length}ポート` : "未接続";
        document.querySelector("#slash-summary").textContent = `${shareDrive || "共有："}${share} / MIDI：${sound} / EMM：${emmExpansion.checked ? "1 MB" : "640 KB"}`;
        emmExpansion.disabled = setupLocked || configuring;
        folderButton.disabled = setupLocked || configuring || !folderSupported;
        folderMode.disabled = setupLocked || configuring;
        folderClear.disabled = setupLocked || configuring || !folder;
        midiButton.disabled = setupLocked || configuring || !midiSupported;
        midiClear.disabled = setupLocked || configuring || !midi;
        document.querySelector("#slash-locked").hidden = !setupLocked;
        document.querySelector("#slash-setup-help").textContent = setupLocked
            ? "変更・解除するには、起動設定に戻ってください。"
            : "";
    }
    function configure(button, status, configureService) {
        button.addEventListener("click", async () => {
            if (setupLocked || configuring) return;
            configuring = true;
            showRunningStatus();
            try { await configureService(); status.hidden = true; status.textContent = ""; }
            catch (error) { if (error.name !== "AbortError") { status.hidden = false; status.textContent = error.message; } }
            finally { configuring = false; showRunningStatus(); }
        });
    }
    configure(folderButton, folderStatus, async () => {
        const writable = folderMode.value === "readwrite";
        const next = await window.showDirectoryPicker({ id: "slash-host", mode: writable ? "readwrite" : "read" });
        folder = next;
        folderWritable = writable;
    });
    folderMode.addEventListener("change", () => {
        if (!folder || setupLocked) return;
        folder = undefined;
        folderWritable = false;
        folderStatus.textContent = "フォルダを選び直してください。";
        folderStatus.hidden = false;
        showRunningStatus();
    });
    folderClear.addEventListener("click", () => {
        if (setupLocked || configuring) return;
        folder = undefined; folderWritable = false;
        fileSession = undefined; fileReply = undefined;
        folderStatus.textContent = "";
        folderStatus.hidden = true;
        showRunningStatus();
    });
    function refreshMidiOutputs() {
        const id = output?.id;
        outputs = [...midi.outputs.values()].filter(port => port.state === "connected").slice(0, 32);
        output = outputs.find(port => port.id === id) || outputs[0];
        showRunningStatus();
    }
    configure(midiButton, midiStatus, async () => {
        const next = await navigator.requestMIDIAccess({ sysex: true });
        if (!next.sysexEnabled) throw new Error("SysExを含むMIDIアクセスが許可されませんでした。");
        panicMidi();
        if (midi) midi.onstatechange = null;
        midi = next;
        midi.onstatechange = refreshMidiOutputs;
        refreshMidiOutputs();
    });
    midiClear.addEventListener("click", () => {
        if (setupLocked || configuring) return;
        panicMidi();
        for (const port of outputs) Promise.resolve(port.close()).catch(() => {});
        if (midi) midi.onstatechange = null;
        midi = output = undefined; outputs = [];
        midiStatus.textContent = "";
        midiStatus.hidden = true;
        showRunningStatus();
    });
    if (!folderSupported) { folderStatus.hidden = false; folderStatus.textContent = "このブラウザでは共有フォルダを利用できません。"; }
    if (!midiSupported) { midiStatus.hidden = false; midiStatus.textContent = "このブラウザではMIDIを利用できません。"; }

    const utf8 = new TextDecoder("utf-8", { fatal: true });
    const sjis = new TextDecoder("shift_jis", { fatal: true });
    const encoder = new TextEncoder();
    let sjisMap;
    function encodeSjis(text) {
        if (!sjisMap) {
            sjisMap = new Map();
            const add = bytes => {
                try {
                    const key = sjis.decode(Uint8Array.from(bytes));
                    if (!sjisMap.has(key)) sjisMap.set(key, bytes);
                } catch { /* Undefined CP932 code. */ }
            };
            for (let i = 0; i < 256; i++) add([i]);
            for (let lead = 0x81; lead <= 0xfc; lead++) {
                if (lead > 0x9f && lead < 0xe0) continue;
                for (let trail = 0x40; trail <= 0xfc; trail++) if (trail !== 0x7f) add([lead, trail]);
            }
        }
        const bytes = [];
        for (const char of text) {
            const encoded = sjisMap.get(char);
            require(encoded, 10);
            bytes.push(...encoded);
        }
        return bytes;
    }
    const u16 = (bytes, at = 0) => bytes[at] | (bytes[at + 1] << 8);
    const u32 = (bytes, at = 0) => (u16(bytes, at) | (u16(bytes, at + 2) << 16)) >>> 0;
    const le16 = n => [n & 255, (n >>> 8) & 255];
    const le32 = n => [...le16(n), ...le16(n >>> 16)];
    const crcTable = Uint32Array.from({ length: 256 }, (_, value) => {
        for (let bit = 0; bit < 8; bit++) value = (value >>> 1) ^ (value & 1 ? 0xedb88320 : 0);
        return value;
    });
    function require(condition, status = 1) { if (!condition) throw { status }; }
    function parts(path) {
        if (!path) return [];
        const split = path.split("/");
        for (const part of split) {
            require(part && part !== "." && part !== ".." && !/[\\:\u0000-\u001f\u007f-\u009f]|[ .]$/.test(part), 10);
            require(!/^\.mz2500-file/i.test(part), 6);
        }
        return split;
    }
    async function openPath(root, name, directory) {
        const components = parts(name);
        const leaf = directory ? null : components.pop();
        require(directory || leaf, 10);
        let handle = root;
        for (const part of components) handle = await handle.getDirectoryHandle(part);
        return directory ? handle : handle.getFileHandle(leaf);
    }
    function makeFileSession(root, writable) {
        const generation = crypto.getRandomValues(new Uint32Array(1))[0] || 1;
        const handles = Array(10).fill(null);
        const serials = Array(10).fill(0);
        const stages = new Map();
        const transactions = new Map();
        const typePaths = new Map();
        let stream;
        const reply = (data = [], position = 0, eof = false) => Uint8Array.from([
            1, +eof, ...le16(data.length), ...le32(generation), ...le32(position), ...data,
        ]);
        function token(body, kind) {
            require(body.length >= 8, 4);
            const found = handles[body[0]];
            require(found && kind === body[1] && kind === found.kind && serials[body[0]] === u16(body, 2), 4);
            require(found.owner === u32(body, 4), 3);
            return found;
        }
        function newHandle(owner, kind, data) {
            const start = kind === 1 ? 0 : 8;
            const end = kind === 1 ? 8 : 10;
            let index = start;
            while (index < end && (handles[index] || serials[index] === 65535)) index++;
            require(index < end, 7);
            handles[index] = { ...data, owner, kind };
            return [index, kind, ...le16(++serials[index]), ...le32(owner)];
        }
        function pathRequest(body, encoded = false) {
            require(body.length >= 6);
            const owner = u32(body);
            require(owner, 3);
            const length = u16(body, 4);
            if (!encoded && length === 65535) {
                const stage = stages.get(owner);
                require(body.length === 6 && stage && stage.bytes.length === stage.total);
                stages.delete(owner);
                return { owner, name: utf8.decode(Uint8Array.from(stage.bytes)) };
            }
            require(body.length === 6 + length);
            return { owner, name: (encoded ? sjis : utf8).decode(body.subarray(6)) };
        }
        async function read(file, offset, count) {
            require(file.size <= 0xffffffff && count && offset + count <= 0xffffffff, 8);
            return new Uint8Array(await file.slice(offset, offset + count).arrayBuffer());
        }
        function reserve(owner) {
            require(owner, 3);
            require(transactions.size < 8 && ![...transactions.values()].some(tx => tx.state <= 3), 7);
            const key = crypto.getRandomValues(new Uint8Array(16));
            const tx = { key, owner, state: 1, chunks: [], size: 0, expected: 0, crc: 0xffffffff, status: 0 };
            transactions.set(key.join(","), tx);
            return tx;
        }
        const snapshot = (key, tx) => tx ? [...key, tx.state, tx.state === 4 ? 2 : tx.state === 1 ? 0 : 3,
            ...le16(tx.state === 4 ? 3 : 1), ...le32(tx.size), ...le32(tx.expected), ...le16(tx.status), 0, 0]
            : [...key, ...Array(16).fill(0)];
        async function absent(directory, name) {
            try { await directory.getFileHandle(name); }
            catch (error) { if (error.name === "NotFoundError") return; throw error; }
            throw { status: 12 };
        }
        async function begin(tx, name, expected, streaming) {
            require(tx.state === 1, 13);
            const path = parts(name);
            require(path.length, 10);
            const leaf = path.pop();
            const directory = await openPath(root, path.join("/"), true);
            await absent(directory, leaf);
            Object.assign(tx, { state: 2, directory, leaf, expected, streaming });
        }
        async function commit(tx, total, checksum) {
            if (tx.state === 4) { require(tx.size === total && (tx.crc ^ -1) >>> 0 === checksum, 20); return; }
            require(tx.state === 2, 13);
            require(total === tx.size && (tx.streaming || total === tx.expected), 14);
            if (((tx.crc ^ -1) >>> 0) !== checksum) {
                tx.state = 6; tx.status = 20; tx.chunks = [];
                throw { status: 20 };
            }
            tx.state = 3;
            tx.expected = total;
            let writer;
            let created = false;
            try {
                // Serialize publishing across emulator tabs. Recheck existence at commit.
                await navigator.locks.request("mz2500-pico-publish", async () => {
                    await absent(tx.directory, tx.leaf);
                    const handle = await tx.directory.getFileHandle(tx.leaf, { create: true });
                    created = true;
                    writer = await handle.createWritable({ mode: "exclusive", keepExistingData: true });
                    require((await handle.getFile()).size === 0, 12);
                    await writer.write(new Blob(tx.chunks));
                    await writer.close();
                    writer = undefined;
                });
                tx.state = 4;
            } catch (error) {
                if (writer) await writer.abort().catch(() => {});
                tx.state = created ? 7 : 6;
                tx.status = created ? 15 : error.status || 11;
                throw { status: tx.status };
            } finally { tx.chunks = []; }
        }
        async function writeRequest(op, body) {
            require(writable, 18);
            if (op === 19) {
                require(body.length === 0);
                return reply([70, 87, 82, 84, ...le16(1), ...le16(1), ...le32(7), ...le16(98), ...le16(8),
                    ...le32(300), ...le32(0), ...le32(0xffffffff), ...le32(0)]);
            }
            if (op === 12) { require(body.length === 4); return reply(reserve(u32(body)).key); }
            if (op === 40) {
                const { owner, name } = pathRequest(body, true);
                const tx = reserve(owner);
                try { await begin(tx, name, 0xffffffff, true); }
                catch (error) { transactions.delete(tx.key.join(",")); throw error; }
                return reply(tx.key);
            }
            require(body.length >= 16);
            const key = body.slice(0, 16), index = key.join(","), tx = transactions.get(index);
            if (op === 16) { require(body.length === 16); return reply(snapshot(key, tx), tx?.size || 0); }
            require(tx, 19);
            if (op === 13) {
                require(body.length >= 44 && u32(body, 16) === tx.owner && u16(body, 24) === 0);
                const expected = u32(body, 20);
                const metadata = body.subarray(26, 42);
                require(metadata[0] === 1 && metadata.subarray(1, 8).every(value => value === 0)
                    && u32(metadata, 8) === expected && u32(metadata, 12) === 0, 17);
                const { name } = pathRequest(Uint8Array.from([...le32(tx.owner), ...body.subarray(42)]));
                await begin(tx, name, expected, false);
                return reply();
            }
            if (op === 14 || op === 41 || op === 53) {
                require(body.length >= 22 && tx.state === 2 && tx.streaming === (op !== 14) && u32(body, 16) === tx.size, 13);
                const count = u16(body, 20);
                require(count > 0 && count <= (op === 53 ? 256 : 98) && body.length === 22 + count && tx.size + count <= tx.expected, 8);
                const data = body.slice(22);
                for (const byte of data) tx.crc = (tx.crc >>> 8) ^ crcTable[(tx.crc ^ byte) & 255];
                tx.chunks.push(data);
                tx.size += count;
                return reply([], tx.size);
            }
            if (op === 15 || op === 42) {
                require(body.length === (op === 42 ? 24 : 20) && tx.streaming === (op === 42));
                await commit(tx, op === 42 ? u32(body, 16) : tx.expected, u32(body, op === 42 ? 20 : 16));
            } else if (op === 17) {
                require(body.length === 16 && tx.state !== 3 && tx.state !== 7, 13);
                if (tx.state <= 2) { tx.state = 5; tx.chunks = []; }
            } else if (op === 18) {
                require(body.length === 16 && tx.state >= 4 && tx.state <= 6, 13);
                transactions.delete(index);
                return reply();
            }
            return reply(snapshot(key, tx), tx.size);
        }
        async function execute(op, payload) {
            require(payload.length >= 8 && u32(payload) === 1);
            const session = u32(payload, 4);
            const body = payload.subarray(8);
            if (op === 1) {
                require(body.length === 0 && (!session || session === generation), 2);
                return reply([70, 73, 76, 69, 1, 0, 1, 1, ...le32(generation), ...le16(128), ...le16(128),
                    ...le16(116), ...le16(1024), 8, 2, 1, 1, ...le32(0xffffffff), // HOS streaming writes require both the open/commit (0x200) and block (0x800) flags.
                    ...le32(0x49f | (writable ? 0xa20 : 0))]);
            }
            require(session === generation, 2);
            if ((op >= 12 && op <= 19) || (op >= 40 && op <= 42) || op === 53) return writeRequest(op, body);
            if (op === 33 || op === 34) {
                const { owner, name } = pathRequest(body, true);
                require(name && !/[\u0000-\u001f\u007f]/.test(name), 10);
                if (op === 33) typePaths.set(owner, { source: name });
                else { require(typePaths.has(owner), 3); typePaths.get(owner).destination = name; }
                return reply();
            }
            if (op === 31) {
                require(body.length === 28);
                const paths = typePaths.get(u32(body));
                require(paths?.destination, 3);
                const flags = body[4], explicitKind = body[5], offset = u16(body, 6);
                require(!(flags & ~7) && (flags & 3) && explicitKind <= 4 && (offset === 0 || offset === 98));
                const suffixes = ["", ".OBJ", ".BTX", ".BSD", ".BRD"];
                const suffixKind = name => Math.max(0, suffixes.indexOf(name.slice(-4).toUpperCase()));
                const metadata = body.slice(8, 24);
                const kind = explicitKind || metadata[1] || (flags & 1 ? suffixKind(paths.source) : 0);
                require(metadata[0] === 1 && kind <= 4, 17);
                let name = paths.destination;
                if (flags & 2) {
                    if (kind && (explicitKind || (flags & 4 && suffixKind(name) !== kind))) name += suffixes[kind];
                } else if (flags & 4 && suffixKind(name) && (!kind || suffixKind(name) === kind)) name = name.slice(0, -4);
                const encoded = encodeSjis(name);
                require(encoded.length && encoded.length <= 114 && offset <= encoded.length, 10);
                metadata[1] = kind;
                if (explicitKind) metadata.set(body.subarray(24, 28), 4);
                if (!kind) metadata.fill(0, 4, 8);
                return reply([...metadata, ...le16(encoded.length), ...encoded.slice(offset, offset + 98)]);
            }
            if ([2, 5, 6, 30].includes(op)) {
                let { owner, name } = pathRequest(body, op === 30);
                const directory = op === 6 || op === 30;
                let pattern;
                if (op === 30) {
                    name = name.replace(/\/$/, "");
                    const slash = name.lastIndexOf("/");
                    if (/[?*]/.test(name.slice(slash + 1))) {
                        const escaped = name.slice(slash + 1).replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
                            .replace(/\\\*/g, ".*").replace(/\\\?/g, ".");
                        pattern = new RegExp(`^${escaped}$`, "iu");
                        name = slash < 0 ? "" : name.slice(0, slash);
                    }
                }
                const handle = await openPath(root, name, directory);
                if (directory) return reply(newHandle(owner, 2, { iterator: handle.entries(), pattern, encoded: op === 30 }));
                const file = await handle.getFile();
                require(file.size <= 0xffffffff, 8);
                return op === 5 ? reply([...le32(file.size), 1]) : reply(newHandle(owner, 1, { file }));
            }
            if (op === 3) {
                require(body.length === 14);
                const { file } = token(body, 1);
                const offset = u32(body, 8), count = u16(body, 12);
                require(count <= 116, 8);
                const data = await read(file, offset, count);
                return reply(data, offset + data.length, offset + data.length >= file.size);
            }
            if (op === 20) {
                require(body.length === 8);
                const { file } = token(body, 1);
                return reply([1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, ...le32(file.size), ...le32(0)]);
            }
            if (op === 4 || op === 8) {
                require(body.length === 8);
                token(body, op === 4 ? 1 : 2);
                handles[body[0]] = null;
                return reply();
            }
            if (op === 7) {
                require(body.length === 12);
                const item = token(body, 2);
                let offset = u16(body, 8);
                const count = u16(body, 10);
                require(count >= 1 && count <= 116, 8);
                if (offset === 65535) { item.record = null; offset = 0; }
                if (!item.record) {
                    require(offset === 0, 8);
                    for (;;) {
                        const entry = await item.iterator.next();
                        if (entry.done) return reply([], 0, true);
                        const [name, handle] = entry.value;
                        if (/^\.mz2500-file/i.test(name) || (item.pattern && !item.pattern.test(name))) continue;
                        const bytes = item.encoded ? encodeSjis(name) : encoder.encode(name);
                        const isFile = handle.kind === "file";
                        const size = isFile ? (await handle.getFile()).size : 0;
                        require(size <= 0xffffffff, 8);
                        item.record = Uint8Array.from([...le16(9 + bytes.length), isFile ? 1 : 2,
                            ...le32(size), ...le16(bytes.length), ...bytes]);
                        break;
                    }
                }
                require(offset < item.record.length, 8);
                const data = item.record.slice(offset, offset + count);
                return reply(data, offset + data.length);
            }
            if (op === 9) {
                require(body.length === 4 && u32(body), 3);
                const owner = u32(body);
                let closed = 0;
                handles.forEach((handle, i) => { if (handle?.owner === owner) { handles[i] = null; closed++; } });
                stages.delete(owner);
                typePaths.delete(owner);
                for (const [index, tx] of transactions) if (tx.owner === owner && tx.state < 3) transactions.delete(index);
                if (stream?.item.owner === owner) stream = undefined;
                return reply([closed]);
            }
            if (op === 10 || op === 11 || op === 25) {
                require(body.length >= 6 && u32(body), 3);
                const owner = u32(body), value = u16(body, 4);
                if (op === 10) {
                    require(body.length === 6 && value <= 1024 && !stages.size, 8);
                    stages.set(owner, { total: value, bytes: [] });
                    return reply();
                }
                if (op === 25) {
                    const data = encoder.encode(pathRequest(body, true).name);
                    require(data.length <= 1024, 8);
                    stages.clear();
                    stages.set(owner, { total: data.length, bytes: [...data] });
                    return reply([], data.length);
                }
                const stage = stages.get(owner);
                require(stage && value === stage.bytes.length && body.length > 6, 8);
                require(value + body.length - 6 <= stage.total, 8);
                stage.bytes.push(...body.subarray(6));
                return reply([], stage.bytes.length);
            }
            if (op >= 50 && op <= 52) {
                const item = token(body, 1);
                if (op === 50) {
                    require(body.length === 16 && !stream?.remaining, 7);
                    const offset = u32(body, 8), remaining = u32(body, 12);
                    require(offset + remaining <= item.file.size, 8);
                    stream = { item, offset, remaining };
                    return reply([1, 0, ...le16(512), ...le32(remaining)]);
                }
                require(stream?.item === item, 4);
                if (op === 52) { require(body.length === 8); stream = undefined; return reply(); }
            }
            throw { status: 9 };
        }
        const submit = (op, payload) => {
            if (op !== 51) return execute(op, payload);
            require(payload.length === 20 && u32(payload) === 1);
            require(u32(payload, 4) === generation, 2);
            const body = payload.subarray(8);
            const item = token(body, 1);
            require(stream?.item === item, 4);
            const { offset, remaining } = stream;
            require(u32(body, 8) === offset && remaining, 13);
            const count = Math.min(512, remaining);
            const nextBlock = () => {
                const start = offset - stream.cacheOffset;
                const data = stream.cache.subarray(start, start + count);
                stream.offset += count;
                stream.remaining -= count;
                return data;
            };
            if (stream.cache && offset + count <= stream.cacheOffset + stream.cache.length)
                return nextBlock();
            return read(item.file, offset, Math.min(64 * 1024, remaining)).then(cache => {
                require(cache.length === Math.min(64 * 1024, remaining), 11);
                stream.cache = cache;
                stream.cacheOffset = offset;
                return nextBlock();
            });
        };
        submit.mode = mode => {
            if (mode < 0) return +writable;
            if (mode && !folderWritable) return -1;
            if (stream || handles.some(Boolean) || stages.size ||
                [...transactions.values()].some(tx => tx.state < 3)) return -2;
            writable = Boolean(mode);
            return +writable;
        };
        return submit;
    }

    let fileSession;
    let fileReply;
    const channels = new Set();
    let midiPendingUntil = 0;
    function panicMidi() {
        if (output?.state === "connected") {
            try {
                output.clear();
                for (const channel of channels) {
                    for (const controller of [64, 120, 123]) output.send([0xb0 | channel, controller, 0]);
                }
            } catch { /* The output was disconnected. */ }
        }
        channels.clear();
        midiPendingUntil = 0;
    }
    window.webPico = {
        setShareDrive(name) { shareDrive = name; showRunningStatus(); },
        encodeFilename: encodeSjis,
        enabled: service => service === 0 ? Boolean(folder) : Boolean(midi),
        fileName() {
            try { return encodeSjis(folder.name); }
            catch { return encoder.encode("HOST"); }
        },
        lockSetup(locked) {
            setupLocked = locked;
            showRunningStatus();
        },
        ready: () => !configuring,
        resetFile() { fileSession = makeFileSession(folder, folderWritable); fileReply = undefined; },
        fileMode(mode) { return fileSession.mode(mode); },
        submitFile(operation, payload) {
            const session = fileSession;
            if (!session) { fileReply = { status: 6, bytes: new Uint8Array() }; return; }
            const complete = bytes => {
                if (session === fileSession) fileReply = { status: 0, bytes };
            };
            const failed = error => {
                if (session !== fileSession) return;
                const status = error.status || ({ NotFoundError: 5, NotAllowedError: 6, TypeMismatchError: 6, TypeError: 10 })[error.name] || 11;
                fileReply = { status, bytes: new Uint8Array() };
            };
            try {
                const result = session(operation, payload);
                if (result instanceof Uint8Array) complete(result);
                else result.then(complete, failed);
            } catch (error) { failed(error); }
        },
        takeFile() { const reply = fileReply; fileReply = undefined; return reply; },
        midiName: index => outputs[index]?.name || undefined,
        selectMidi(index) {
            const next = outputs[index];
            if (next?.state !== "connected") return false;
            if (output !== next) { panicMidi(); output = next; }
            showRunningStatus();
            return true;
        },
        midiReady: () => output?.state === "connected",
        midiPending: () => performance.now() < midiPendingUntil,
        sendMidi(bytes, delay) {
            try {
                if (output?.state !== "connected") return false;
                const timestamp = performance.now() + delay;
                output.send(bytes, timestamp);
                midiPendingUntil = Math.max(midiPendingUntil, timestamp);
                if (bytes[0] < 0xf0) channels.add(bytes[0] & 15);
                return true;
            } catch { return false; }
        },
        panicMidi,
    };
    emmExpansion.addEventListener("change", showRunningStatus);
    showRunningStatus();
    window.addEventListener("pagehide", panicMidi);
})();
