(() => {
    // The emulated files stay in MEMFS. Host files are replaced only at a save boundary.
    window.createMediaStorage = ({ readFile, changed, confirmRemoval }) => {
        const disks = new Map();
        let saving = false;
        const label = slot => slot <= 4 ? "FD" + slot : "HD" + (slot - 4);
        const notify = () => changed({
            saving,
            dirty: [...disks].filter(([, disk]) => disk.dirty).map(([slot]) => label(slot)),
        });
        return {
            register(slot, disk) {
                if (slot < 1 || slot > 6) return;
                if (disks.get(slot)?.dirty) throw new Error(label(slot) + "に未保存の変更があります。");
                disks.set(slot, { ...disk, dirty: false });
                notify();
            },
            writable: slot => Boolean(disks.get(slot)?.handle || disks.get(slot)?.temporary),
            dirty: () => [...disks.values()].some(disk => disk.dirty),
            markDirty(slot) {
                const disk = disks.get(slot);
                if (!disk?.handle && !disk?.temporary) return false;
                if (!disk.dirty) {
                    disk.dirty = true;
                    notify();
                }
                return true;
            },
            remove(slot) {
                if (disks.get(slot)?.dirty) throw new Error(label(slot) + "に未保存の変更があります。");
                disks.delete(slot);
                notify();
            },
            async flush(slot = 0, removing = false) {
                if (saving) throw new Error("メディアを保存中です。");
                saving = true;
                notify();
                try {
                    for (const [target, disk] of disks) {
                        if (disk.temporary || !disk.dirty || (slot && target !== slot)) continue;
                        let writer;
                        try {
                            if (!disk.handle) throw new Error("書き込み許可がありません。");
                            const current = await disk.handle.getFile();
                            if (current.size !== disk.file.size || current.lastModified !== disk.file.lastModified)
                                throw new Error("PC上でイメージが変更されています。");
                            const bytes = readFile(disk.path);
                            writer = await disk.handle.createWritable({ keepExistingData: false, mode: "exclusive" });
                            await writer.write(bytes);
                            await writer.close();
                            writer = undefined;
                            disk.file = await disk.handle.getFile();
                            await disk.saved?.(disk.file, bytes);
                            disk.dirty = false;
                        } catch (error) {
                            if (writer) await writer.abort().catch(() => {});
                            throw new Error(label(target) + "の保存に失敗しました。 " + error.message);
                        }
                    }
                    // Only release temporary images after every drive has been approved.
                    if (removing) {
                        const approved = [];
                        for (const [target, disk] of disks) {
                            if (!disk.temporary || !disk.dirty || (slot && slot !== target)) continue;
                            if (!await confirmRemoval(target, disk)) throw new Error("取り出しをキャンセルしました。");
                            approved.push(disk);
                        }
                        for (const disk of approved) disk.dirty = false;
                    }
                } finally {
                    saving = false;
                    notify();
                }
            },
        };
    };
})();
