// A revision is a build label, not an authenticity check. Do not use filenames.
((root) => {
    function readIplRevision(bytes) {
        if (!(bytes instanceof Uint8Array) || bytes.length !== 0x8000) return null;
        const field = bytes.subarray(0x7fe0);
        if (String.fromCharCode(...field.subarray(0,10)) !== "IPL_COMPAT") return null;
        const legacy = String.fromCharCode(...field);
        const match = /^(IPL_COMPAT r[1-9][0-9]{0,8})\x00+(?![\s\S])/.exec(legacy);
        if (match) return match[1];
        // Do not reinterpret a broken legacy label as binary 32.114.x.
        if (field[10] === 32 && field[11] === 114) return null;
        if (field.subarray(14).some(value => value !== 0)) return null;
        return `IPL_COMPAT ${field[10]}.${field[11]}.${field[12] | (field[13] << 8)}`;
    }
    root.readIplRevision = readIplRevision;
    if (typeof module !== "undefined") module.exports = {readIplRevision};
})(globalThis);
