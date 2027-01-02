(() => {
    const canvas = document.querySelector('#canvas');
    const button = document.querySelector('#record-toggle');
    const status = document.querySelector('#record-status');
    if (!canvas || !button) return;
    const supported = typeof MediaRecorder !== 'undefined' && typeof canvas.captureStream === 'function';
    let session = null, starting = false;
    const outputNode = () => window.Module?.SDL2?.audio?.scriptProcessorNode;
    const elapsed = start => {
        const seconds = Math.floor((performance.now() - start) / 1000);
        return String(Math.floor(seconds / 60)).padStart(2, '0') + ':' + String(seconds % 60).padStart(2, '0');
    };
    const cleanup = value => {
        try { value.node.disconnect(value.destination); } catch {}
        for (const track of value.stream.getTracks()) track.stop();
    };
    const refresh = () => {
        button.disabled = !supported || starting || (!session && !outputNode());
        button.textContent = session ? '■ 停止して保存' : '録画開始';
        button.setAttribute('aria-pressed', String(Boolean(session)));
        if (session) {
            status.textContent = '録画中 ' + elapsed(session.started);
            if (outputNode() !== session.node && session.recorder.state !== 'inactive') session.recorder.stop();
        }
    };
    button.addEventListener('click', async () => {
        if (session) {
            if (session.recorder.state !== 'inactive') session.recorder.stop();
            return;
        }
        if (starting) return;
        starting = true;
        refresh();
        let value;
        try {
            const node = outputNode();
            if (!node) throw new Error('エミュレータを起動してください。');
            await node.context.resume();
            const stream = canvas.captureStream(30);
            const destination = node.context.createMediaStreamDestination();
            value = { stream, destination, node, chunks: [], started: performance.now() };
            node.connect(destination);
            for (const track of destination.stream.getAudioTracks()) stream.addTrack(track);
            const mimeType = ['video/mp4;codecs=avc1.42001E,mp4a.40.2', 'video/mp4', 'video/webm;codecs=vp8,opus', 'video/webm;codecs=vp9,opus', 'video/webm']
                .find(type => MediaRecorder.isTypeSupported(type));
            const recorder = value.recorder = new MediaRecorder(stream, mimeType ? { mimeType } : {});
            recorder.addEventListener('dataavailable', event => {
                if (event.data.size) value.chunks.push(event.data);
            });
            recorder.addEventListener('error', () => {
                value.failed = true;
                status.textContent = '録画に失敗しました。';
                if (recorder.state !== 'inactive') recorder.stop();
            });
            recorder.addEventListener('stop', () => {
                cleanup(value);
                if (session === value) session = null;
                if (value.chunks.length) {
                    const blob = new Blob(value.chunks, { type: recorder.mimeType || value.chunks[0].type });
                    const extension = blob.type.includes('mp4') ? 'mp4' : 'webm';
                    const url = URL.createObjectURL(blob);
                    const link = document.createElement('a');
                    link.href = url;
                    link.download = 'mz2500-' + new Date().toISOString().replace(/[:.]/g, '-') + '.' + extension;
                    document.body.append(link);
                    link.click();
                    link.remove();
                    setTimeout(() => URL.revokeObjectURL(url), 60000);
                    status.textContent = value.failed ? '録画を中断しました。保存した動画を確認してください。' : '動画をダウンロードしました。';
                } else status.textContent = '録画データを取得できませんでした。';
                value.chunks.length = 0;
                refresh();
            }, { once: true });
            recorder.start(1000);
            session = value;
        } catch (error) {
            if (value) cleanup(value);
            status.textContent = '録画を開始できませんでした。' + (error.message || '');
        } finally {
            starting = false;
            refresh();
        }
    });
    window.addEventListener('beforeunload', event => {
        if (session) { event.preventDefault(); event.returnValue = ''; }
    });
    if (!supported) {
        status.textContent = 'このブラウザは録画に対応していません。';
        button.title = status.textContent;
    }
    setInterval(refresh, 250);
    refresh();
})();
