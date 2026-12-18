(() => {
    "use strict";
    const names = {1:"DISK1.d88", 2:"DISK2.d88", 5:"slash64.hdd"};
    async function newFolder(directory) {
        const now = new Date();
        const pad = n => String(n).padStart(2, "0");
        const base = "slash-" + now.getFullYear() + pad(now.getMonth()+1) + pad(now.getDate()) +
            "-" + pad(now.getHours()) + pad(now.getMinutes()) + pad(now.getSeconds());
        for (let n = 0; n < 1000; n++) {
            const name = n ? base + "-" + pad(n) : base;
            try {
                await directory.getDirectoryHandle(name);
            } catch (error) {
                if (error.name === "TypeMismatchError") continue;
                if (error.name !== "NotFoundError") throw error;
                return directory.getDirectoryHandle(name, {create:true});
            }
        }
        throw Error("新しいフォルダ名を確保できません。");
    }
    async function prepare(slots, images, directory) {
        const disks = [];
        for (const slot of slots) {
            const {sha256, size} = images[slot];
            if (!/^[a-f0-9]{64}$/.test(sha256)) throw Error("イメージ情報が不正です。");
            const name = names[slot];
            const response = await fetch("slash-" + sha256 + (slot === 5 ? ".hdd" : ".d88"));
            if (!response.ok) throw Error(name + " を取得できません。");
            const bytes = new Uint8Array(await response.arrayBuffer());
            if (bytes.length !== size || (slot === 5 ? !size || size % 256 :
                size < 688 || new DataView(bytes.buffer).getUint32(28, true) !== size))
                throw Error(name + " のサイズが一致しません。");
            if (globalThis.crypto?.subtle) {
                const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
                if (Array.from(digest, v => v.toString(16).padStart(2,"0")).join("") !== sha256)
                    throw Error(name + " の内容が一致しません。");
            }
            disks.push({slot, name, bytes, handle:undefined, file:undefined});
        }
        if (!directory) return disks;
        const folder = await newFolder(directory);
        for (const disk of disks) {
            const handle = await folder.getFileHandle(disk.name, {create:true});
            if ((await handle.getFile()).size) throw Error("既存のファイルは上書きできません。");
            const writer = await handle.createWritable();
            try {
                await writer.write(disk.bytes);
                await writer.close();
            } catch (error) {
                await writer.abort().catch(() => {});
                throw error;
            }
            disk.displayPath = [directory.name, folder.name, disk.name].filter(Boolean).join("/");
            disk.handle = handle;
            disk.file = await handle.getFile();
        }
        return disks;
    }
    window.prepareSlashBoot = prepare;
})();
