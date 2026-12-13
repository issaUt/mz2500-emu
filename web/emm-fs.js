// MZ-2500 standard EMM disk, 256-byte records and 512-byte allocation blocks.
(() => {
    const capacity = 640 * 1024;
    const bitmap = 0xf00;
    const directory = 0x1000;
    const firstBlock = 0x18;
    const totalBlocks = capacity / 512;
    const suffixes = ["", "OBJ", "BTX", "BSD", "BRD"];
    const view = bytes => new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const word = (bytes, offset) => view(bytes).getUint16(offset, true);
    const put = (bytes, offset, value) => view(bytes).setUint16(offset, value, true);

    function emptyDisk() {
        const bytes = new Uint8Array(capacity);
        bytes[bitmap + 1] = firstBlock;
        put(bytes, bitmap + 2, firstBlock);
        put(bytes, bitmap + 4, totalBlocks);
        bytes[bitmap + 255] = 1;
        bytes[directory] = 0x80;
        return bytes;
    }

    function verify(bytes) {
        if (bytes.length !== capacity || bytes[bitmap + 1] !== firstBlock ||
            word(bytes, bitmap + 4) !== totalBlocks || bytes[bitmap + 255] !== 1)
            throw new Error("標準640 KiBのEMMファイルシステムではありません。");
    }

    function entries(bytes) {
        verify(bytes);
        const result = [];
        for (let i = 1; i < 64; i++) {
            const at = directory + 32 * i;
            const mode = bytes[at];
            if (!mode) continue;
            const rawName = bytes.slice(at + 1, at + 18);
            const end = rawName.findIndex(value => value === 0 || value === 13);
            const name = new TextDecoder("shift_jis", { fatal: true }).decode(rawName.slice(0, end < 0 ? undefined : end));
            result.push({ at, mode, name, length: word(bytes, at + 20), record: word(bytes, at + 30),
                load: word(bytes, at + 22), exec: word(bytes, at + 24) });
        }
        return result;
    }

    function dataRecord(bytes, record, count) {
        if (record < firstBlock * 2 || record * 256 + count > bytes.length)
            throw new Error("EMMのファイル位置が範囲外です。");
        return bytes.subarray(record * 256, record * 256 + count);
    }

    function extract(bytes, entry) {
        const { mode, record, length } = entry;
        if (mode === 1 || mode === 2) return dataRecord(bytes, record, length).slice();
        if (mode === 3) {
            const result = new Uint8Array(length);
            let next = record;
            const visited = new Set();
            for (let offset = 0; offset < length; offset += 254) {
                if (visited.has(next)) throw new Error("BSDのレコードが循環しています。");
                visited.add(next);
                const part = dataRecord(bytes, next, 256);
                result.set(part.subarray(0, Math.min(254, length - offset)), offset);
                next = word(part, 254);
            }
            return result;
        }
        if (mode === 4) {
            const result = new Uint8Array(length * 32);
            const table = dataRecord(bytes, record, 256);
            if (result.length > capacity || Math.ceil(result.length / 4096) > 128)
                throw new Error("BRDのサイズが範囲外です。");
            for (let i = 0; i * 4096 < result.length; i++) {
                const offset = i * 4096;
                result.set(dataRecord(bytes, word(table, i * 2), Math.min(4096, result.length - offset)), offset);
            }
            return result;
        }
        throw new Error("このファイル種別は書き出せません。");
    }

    const sjis = new TextDecoder("shift_jis", { fatal: true });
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
            if (!encoded) throw new Error("EMMのファイル名に使用できない文字があります。");
            bytes.push(...encoded);
        }
        return bytes;
    }

    // Match slash's SLEX_NATIVE_ORIGIN (sdk/native/EXECUTABLE_FOOTER.INC).
    // Invalid or unknown footers leave ordinary OBJ metadata unchanged.
    function slashOrigin(data) {
        if (data.length < 16 || data.length > 49152) return 0;
        const at = data.length - 16;
        const magic = String.fromCharCode(...data.subarray(at, at + 8));
        const abi = data[at + 8], flags = data[at + 9];
        if (magic === "slashAPP") {
            if (abi !== 1 || (flags & 0xf9) !== 0 || word(data, at + 10) !== 0x4000 ||
                word(data, at + 12) !== 0 || word(data, at + 14) !== 0) return 0;
            return 0x4000;
        }
        if (magic !== "slashCMD" || (abi !== 6 && abi !== 7) || flags > 2 ||
            data.length > (abi === 6 ? 8192 : 16384) ||
            (abi === 7 && data.length > 8192 && flags === 1) ||
            word(data, at + 10) !== 0xe000) return 0;
        const work = word(data, at + 12), stack = word(data, at + 14);
        if (work < 1 || work > 4096 || stack < 1 || stack > 992) return 0;
        return 0x6000;
    }

    function insert(bytes, name, data, load, exec) {
        const match = /^(.+)\.(OBJ|BTX|BSD|BRD)$/i.exec(name);
        if (!match) throw new Error("拡張子は .OBJ、.BTX、.BSD、.BRD のいずれかを指定してください。");
        const mode = suffixes.indexOf(match[2].toUpperCase());
        const origin = mode === 1 && (load === undefined || exec === undefined) ? slashOrigin(data) : 0;
        load = load === undefined ? origin : load;
        exec = exec === undefined ? origin : exec;
        const base = match[1];
        const encoded = encodeSjis(base);
        if (!encoded.length || encoded.length > 16 || /[\\/:*?"<>|\x00-\x1f]/.test(base))
            throw new Error("EMMのファイル名は、使用可能な文字で16バイトまでです。");
        if (data.length > capacity || (mode !== 4 && data.length > 65535))
            throw new Error("ファイルがEMMの形式で扱えるサイズを超えています。");
        if (entries(bytes).some(entry => entry.name.toUpperCase() === base.toUpperCase()))
            throw new Error("同名のファイルがあります。");
        let at = directory + 32;
        while (at < directory + 2048 && bytes[at]) at += 32;
        if (at === directory + 2048) throw new Error("EMMのディレクトリに空きがありません。");

        // Make the new directory and allocation map visible together.
        const target = bytes.slice();
        let allocated = 0;
        function allocate(count) {
            let run = 0;
            for (let block = firstBlock; block < totalBlocks; block++) {
                const index = block - firstBlock;
                const used = target[bitmap + 6 + (index >> 3)] & (1 << (index & 7));
                run = used ? 0 : run + 1;
                if (run !== count) continue;
                const first = index - count + 1;
                for (let n = first; n <= index; n++) target[bitmap + 6 + (n >> 3)] |= 1 << (n & 7);
                allocated += count;
                const start = (first + firstBlock) * 512;
                target.fill(0, start, start + count * 512);
                return start / 256;
            }
            throw new Error("EMMに必要な連続空き領域がありません。");
        }
        let record;
        if (mode === 3) {
            const count = Math.max(1, Math.ceil(data.length / 254));
            record = allocate(Math.ceil(count / 2));
            for (let i = 0; i < count; i++) {
                const at = (record + i) * 256;
                target.set(data.subarray(i * 254, (i + 1) * 254), at);
                if (i + 1 < count) put(target, at + 254, record + i + 1);
            }
        } else if (mode === 4) {
            const count = Math.max(1, Math.ceil(data.length / 4096));
            if (count > 128) throw new Error("BRDのサイズが範囲外です。");
            record = allocate(1);
            for (let i = 0; i < count; i++) {
                const chunk = allocate(8);
                put(target, record * 256 + i * 2, chunk);
                target.set(data.subarray(i * 4096, (i + 1) * 4096), chunk * 256);
            }
        } else {
            record = allocate(Math.max(1, Math.ceil(data.length / 512)));
            target.set(data, record * 256);
        }
        put(target, bitmap + 2, word(target, bitmap + 2) + allocated);
        target.fill(0, at, at + 32);
        target[at] = mode;
        target.fill(13, at + 1, at + 18);
        target.set(encoded, at + 1);
        put(target, at + 20, mode === 4 ? Math.ceil(data.length / 32) : data.length);
        put(target, at + 22, load);
        put(target, at + 24, exec);
        const now = new Date();
        const year = now.getFullYear() % 100;
        const month = now.getMonth() + 1;
        const day = now.getDate();
        const hour = now.getHours();
        const minute = now.getMinutes();
        target.set([
            (Math.floor(year / 10) << 4) | (year % 10),
            (Math.floor(month / 10) << 7) | ((month % 10) << 3) | (Math.floor(day / 10) << 1) | ((day % 10) >> 3),
            (((day % 10) & 7) << 5) | (Math.floor(hour / 10) << 3) | ((hour % 10) >> 1),
            (((hour % 10) & 1) << 7) | (Math.floor(minute / 10) << 4) | (minute % 10),
        ], at + 26);
        put(target, at + 30, record);
        return target;
    }

    window.emmFs = { capacity, emptyDisk, entries, extract, insert, suffixes };
})();
