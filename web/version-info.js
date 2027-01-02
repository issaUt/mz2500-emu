// Optional ROM identification: never rejects or replaces a selected ROM.
((root) => {
    async function readFontRevision(bytes, catalog) {
        if (!(bytes instanceof Uint8Array) || catalog?.schema_version !== 1 ||
            catalog.algorithm !== "sha256" || !Array.isArray(catalog.roms)) return null;
        const entries = catalog.roms.filter(entry => entry && entry.size === bytes.byteLength &&
            /^[0-9]+(?:\.[0-9]+){2}$/.test(entry.version) && /^[0-9a-f]{64}$/.test(entry.sha256));
        if (!entries.length || !root.crypto?.subtle) return null;
        const digest = new Uint8Array(await root.crypto.subtle.digest("SHA-256", bytes));
        const hex = Array.from(digest, b => b.toString(16).padStart(2, "0")).join("");
        return entries.find(entry => entry.sha256 === hex)?.version || null;
    }
    if (typeof module !== "undefined") module.exports = {readFontRevision};
    if (!root.document) return;
    const dialog = document.createElement("dialog");
    dialog.id = "version-info-dialog";
    dialog.className = "fd-dialog";
    dialog.setAttribute("aria-labelledby", "version-info-title");
    dialog.innerHTML = '<h2 id="version-info-title">バージョン情報</h2><dl class="version-info-list"></dl><form method="dialog"><button autofocus>閉じる</button></form>';
    document.body.append(dialog);
    const list = dialog.querySelector("dl");
    let generation = 0, opener;
    dialog.addEventListener("close", () => { ++generation; opener?.focus(); });
    let catalog;
    const loadCatalog = () => catalog ||= fetch("font-rom-versions.json", {cache:"no-store"})
        .then(response => response.ok ? response.json() : null).catch(() => null);
    root.openRomVersionInformation = async info => {
        const current = ++generation;
        opener = document.activeElement;
        list.replaceChildren();
        const row = (label, value) => {
            const dt = document.createElement("dt"), dd = document.createElement("dd");
            dt.textContent = label; dd.textContent = value;
            list.append(dt, dd); return dd;
        };
        row("Web", info.webVersion.replace(/^Web\s+v?/, ""));
        row("Core", info.coreVersion.replace(/^Core\s+v?/, "") || "読み込み中");
        row("IPL ROM", info.iplName);
        if (info.iplRevision) row("IPLC", info.iplRevision.slice(11));
        row("KANJI ROM", info.kanjiName);
        const font = row("互換フォント", info.fontRevision === undefined && info.fontBytes ? "識別中" : info.fontRevision || "版識別なし");
        if (!dialog.open) dialog.showModal();
        if (info.fontRevision !== undefined || !info.fontBytes) return;
        try {
            const revision = await readFontRevision(info.fontBytes, await loadCatalog());
            if (current === generation && dialog.open) font.textContent = revision || "版識別なし";
        } catch (_) {
            if (current === generation && dialog.open) font.textContent = "版識別なし";
        }
    };
})(globalThis);
