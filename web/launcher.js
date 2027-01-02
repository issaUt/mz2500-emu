(() => {
    const screen = document.querySelector("#canvas");
    const mouseCaptureButton = document.querySelector("#mouse-capture");
    const mouseCaptureStatus = document.querySelector("#mouse-capture-status");
    let mouseInfo={mode:'iocs',valid:false},mouseTarget=[-1,-1];
    let mouseTapPending=false,mouseInputGeneration=0;
    let mouseDelta=[0,0], mouseButtonBits=0, mouseToggleKey=false;
    let touchMouse=false, mouseControlEnabled=false, screenPointer=null;
    const mouseHolds=new Map(), mousePulses=new Map(), mouseButtonWidgets=[];
    const pointerCaptured=()=>document.pointerLockElement===screen;
    const mouseCaptured=()=>touchMouse||pointerCaptured();
    const supportsTouch=()=>navigator.maxTouchPoints>0||matchMedia('(any-pointer: coarse)').matches;
    const touchMouseTools=document.createElement('div');touchMouseTools.className='touch-mouse-tools';
    const touchMouseToggle=document.createElement('button');touchMouseToggle.type='button';touchMouseToggle.id='touch-mouse-toggle';touchMouseToggle.disabled=true;
    touchMouseTools.append(touchMouseToggle);
    document.querySelector('.gamepad').before(touchMouseTools);
    const clearMouseInput=()=>{mouseInputGeneration=(mouseInputGeneration+1)>>>0;mouseTapPending=false;mouseDelta=[0,0];mouseTarget=[-1,-1];mouseButtonBits=0;screenPointer=null;mouseHolds.clear();mousePulses.clear();syncMouseButtons();};
    function syncMouseButtons(){for(const {button,bit,alwaysVisible} of mouseButtonWidgets){button.disabled=!touchMouse||!mouseControlEnabled;button.hidden=!touchMouse&&!alwaysVisible;button.toggleAttribute('data-pressed',Boolean(mouseButtonBits&bit));button.setAttribute('aria-pressed',String(Boolean(mouseButtonBits&bit)));}}
    function updateMouseCapture(){
        const captured=mouseCaptured();
        mouseCaptureButton.textContent=captured?'マウス解除':'マウス操作';mouseCaptureButton.setAttribute('aria-pressed',String(captured));
        touchMouseToggle.textContent=touchMouse?'マウス操作 OFF':'マウス操作 ON';touchMouseToggle.setAttribute('aria-pressed',String(touchMouse));touchMouseToggle.disabled=!mouseControlEnabled;
        mouseCaptureStatus.textContent=touchMouse?'タッチマウス有効・画面をなぞって移動':pointerCaptured()?'マウス取得中・Escで解除':'';
        document.body.classList.toggle('touch-mouse-active',touchMouse);syncMouseButtons();updateMouseAvailability();
        document.dispatchEvent(new Event('touchmousechange'));
    }
    function setTouchMouse(enabled){
        touchMouse=Boolean(enabled&&mouseControlEnabled);clearMouseInput();
        if(touchMouse&&pointerCaptured())document.exitPointerLock();
        updateMouseCapture();
    }
    function setMouseCapture(enabled){
        if(!enabled){touchMouse=false;if(pointerCaptured())document.exitPointerLock();clearMouseInput();updateMouseCapture();return;}
        if(!mouseControlEnabled)return;
        if(matchMedia('(hover:none) and (pointer:coarse)').matches){setTouchMouse(true);return;}
        if(pointerCaptured())return;
        if(!screen.requestPointerLock){mouseCaptureStatus.textContent='このブラウザではマウス取得を利用できません。';return;}
        try{screen.focus({preventScroll:true});screen.requestPointerLock()?.catch(()=>{mouseCaptureStatus.textContent='マウス操作ボタンから再度取得してください。';});}
        catch{mouseCaptureStatus.textContent='マウス操作ボタンから再度取得してください。';}
    }
    function createMouseButton(bit,label,alwaysVisible=false){
        const button=document.createElement('button');button.type='button';button.textContent=label;button.dataset.mouseButton=String(bit);button.hidden=true;
        mouseButtonWidgets.push({button,bit,alwaysVisible});
        const release=e=>{if(!mouseHolds.has(e.pointerId))return;mouseHolds.delete(e.pointerId);mouseButtonBits=[...mouseHolds.values()].reduce((a,b)=>a|b,0);syncMouseButtons();};
        button.title='触れている間だけ押下、離すと解放';
        button.addEventListener('pointerdown',e=>{if(!touchMouse||!mouseControlEnabled||e.button!==0)return;e.preventDefault();mouseHolds.set(e.pointerId,bit);mouseButtonBits=[...mouseHolds.values()].reduce((a,b)=>a|b,0);if(screenPointer)screenPointer.tap=false;button.setPointerCapture(e.pointerId);syncMouseButtons();});
        for(const type of ['pointerup','pointercancel','lostpointercapture'])button.addEventListener(type,release);
        return button;
    }
    touchMouseTools.prepend(createMouseButton(1,'マウス左'),createMouseButton(2,'マウス右'));
    touchMouseToggle.addEventListener('click',()=>setTouchMouse(!touchMouse));
    mouseCaptureButton.addEventListener('click',event=>{if(event.pointerType==='touch'&&!mouseCaptured())setTouchMouse(true);else setMouseCapture(!mouseCaptured());});
    const touchOnlyMouse=matchMedia('(hover:none) and (pointer:coarse)');
    const updateMouseAvailability=()=>{mouseCaptureButton.hidden=false;touchMouseToggle.hidden=true;touchMouseTools.hidden=!supportsTouch()||!touchMouse;};
    touchOnlyMouse.addEventListener('change',updateMouseAvailability);updateMouseAvailability();updateMouseCapture();
    document.addEventListener('pointerlockchange',()=>{clearMouseInput();updateMouseCapture();});
    document.addEventListener('pointerlockerror',()=>{mouseCaptureStatus.textContent='マウス取得が許可されませんでした。';});
    document.addEventListener('mousemove',e=>{if(pointerCaptured()){if(mouseInfo.mode==='iocs'&&mouseInfo.valid){if(mouseTarget[0]<0)mouseTarget=[mouseInfo.x*640/mouseInfo.width,mouseInfo.y*400/mouseInfo.height];const r=screen.getBoundingClientRect();mouseTarget=[Math.max(0,Math.min(639,mouseTarget[0]+e.movementX*640/r.width)),Math.max(0,Math.min(399,mouseTarget[1]+e.movementY*448/r.height))];}mouseDelta[0]=Math.max(-32768,Math.min(32767,mouseDelta[0]+e.movementX));mouseDelta[1]=Math.max(-32768,Math.min(32767,mouseDelta[1]+e.movementY));}});
    for(const type of ['mousedown','mouseup'])document.addEventListener(type,e=>{if(!pointerCaptured())return;const bit=e.button===0?1:e.button===2?2:0;if(type==='mousedown')mouseButtonBits|=bit;else mouseButtonBits&=~bit;e.preventDefault();e.stopImmediatePropagation();},true);
    function targetMouse(e){const r=screen.getBoundingClientRect();mouseTarget=[Math.max(0,Math.min(639,Math.round((e.clientX-r.left)*640/r.width))),Math.max(0,Math.min(399,Math.round((e.clientY-r.top)*448/r.height-24)))];}
    function inMouseScreen(e){const r=screen.getBoundingClientRect();const y=(e.clientY-r.top)*448/r.height;return e.clientX>=r.left&&e.clientX<r.right&&y>=24&&y<424;}
    screen.addEventListener('pointerdown',e=>{if(!touchMouse||!mouseControlEnabled||e.pointerType==='mouse'||!inMouseScreen(e))return;e.preventDefault();if(screenPointer)return;screen.setPointerCapture(e.pointerId);targetMouse(e);screenPointer={id:e.pointerId,x:e.clientX,y:e.clientY,start:performance.now(),distance:0,tap:!mouseButtonBits};});
    screen.addEventListener('pointermove',e=>{
        if(!touchMouse||screenPointer?.id!==e.pointerId)return;e.preventDefault();const r=screen.getBoundingClientRect(),dx=e.clientX-screenPointer.x,dy=e.clientY-screenPointer.y;
        if(inMouseScreen(e)){targetMouse(e);mouseDelta[0]=Math.max(-32768,Math.min(32767,mouseDelta[0]+dx*640/r.width));mouseDelta[1]=Math.max(-32768,Math.min(32767,mouseDelta[1]+dy*448/r.height));}
        screenPointer.distance+=Math.abs(dx)+Math.abs(dy);screenPointer.x=e.clientX;screenPointer.y=e.clientY;if(mouseButtonBits)screenPointer.tap=false;
    });
    function finishMouseTouch(e){if(screenPointer?.id!==e.pointerId)return;const p=screenPointer;screenPointer=null;if(e.type==='pointerup'&&p.tap&&p.distance<=6&&performance.now()-p.start<350&&!mouseButtonBits&&inMouseScreen(e)){targetMouse(e);mouseTapPending=true;}}
    for(const type of ['pointerup','pointercancel','lostpointercapture'])screen.addEventListener(type,finishMouseTouch);
    for(const type of ['pointerup','pointercancel'])document.addEventListener(type,e=>{
        const bit=mouseHolds.get(e.pointerId);
        if(bit){mouseHolds.delete(e.pointerId);mouseButtonBits=[...mouseHolds.values()].reduce((a,b)=>a|b,0);if(type==='pointercancel')mousePulses.delete(bit);syncMouseButtons();}
        finishMouseTouch(e);
    },true);
    window.addEventListener('pagehide',()=>setMouseCapture(false));
    screen.addEventListener('contextmenu',e=>{if(mouseCaptured())e.preventDefault();});
    document.addEventListener('keydown',e=>{if(e.code==='Escape'&&touchMouse){setTouchMouse(false);return;}if(e.code==='Enter'&&e.ctrlKey&&(mouseCaptured()||document.activeElement===screen)){e.preventDefault();e.stopImmediatePropagation();if(!e.repeat){mouseToggleKey=true;setMouseCapture(!mouseCaptured());}}},true);
    document.addEventListener('keyup',e=>{if(e.code==='Enter'&&mouseToggleKey){mouseToggleKey=false;e.preventDefault();e.stopImmediatePropagation();}},true);
    window.addEventListener('blur',()=>setMouseCapture(false));
    document.addEventListener('visibilitychange',()=>{if(document.hidden)setMouseCapture(false);});

    const tabs = [...document.querySelectorAll(".work-tabs [role=tab]")];
    const debugRun = document.querySelector("#debug-run");
    const debugStep = document.querySelector("#debug-step");
    const debugStatus = document.querySelector("#debug-status");
    const cpuClock = document.querySelector("#cpu-clock");
    const executionSpeed = document.querySelector("#execution-speed");
    const executionRate = document.querySelector("#execution-rate");
    if (document.body.hasAttribute("data-legacy-core")) {
        for (const option of cpuClock.options) option.disabled = Number(option.value) > 6000000;
    }
    const frameSkip = document.querySelector("#frame-skip");
    try {
        const saved = localStorage.getItem("frame-skip");
        if (saved && /^[0-4]$/.test(saved)) frameSkip.value = saved;
    } catch {}
    let divisor = Number(frameSkip.value);
    frameSkip.addEventListener("change", () => {
        divisor = Number(frameSkip.value);
        try { localStorage.setItem("frame-skip", frameSkip.value); } catch {}
        if (running && !paused) executionRate.textContent = "計測中";
    });
    let timingRequest = 0;
    for (const [element, key] of [[cpuClock,"cpu-clock"],[executionSpeed,"execution-speed"]]) {
        try {
            const value = localStorage.getItem(key);
            if ([...element.options].some(option => option.value === value)) element.value = value;
        } catch {}
        element.addEventListener("change", () => {
            try { localStorage.setItem(key, element.value); } catch {}
            timingRequest = (Number(cpuClock.value) / 1000000) | (Number(executionSpeed.value) << 8);
            executionRate.textContent = "計測中";
        });
    }
    const debugRegisters = document.querySelector("#debug-registers");
    const debugLine = document.querySelector("#debug-line");
    const debugSend = document.querySelector("#debug-send");
    const debugLog = document.querySelector("#debug-terminal-output");
    let debuggerLine = "";
    let debuggerComposing = false;
    const appendDebuggerOutput = text => {
        debugLog.textContent = (debugLog.textContent + text).slice(-24000);
        debugLog.scrollTop = debugLog.scrollHeight;
    };
    if (document.body.hasAttribute("data-legacy-core") && Number(cpuClock.value) > 6000000) cpuClock.value = "6000000";
    function submitDebuggerLine(backwards = false) {
        if (debuggerComposing) return;
        const command = debugLine.value.replace(/[\uff01-\uff5e]/g,
            char => String.fromCharCode(char.charCodeAt(0) - 0xfee0)).trim();
        if (debuggerLine || debugLine.disabled) return;
        debuggerLine = command ? command.replace(/^\S+/, verb => verb.toLowerCase()) : backwards ? "\t" : " ";
        appendDebuggerOutput("\n> " + command + "\n");
        debugLine.value = "";
    }
    debugSend.addEventListener("click", () => submitDebuggerLine());
    debugLine.addEventListener("compositionstart", () => { debuggerComposing = true; });
    debugLine.addEventListener("compositionend", () => { debuggerComposing = false; });
    debugLine.addEventListener("blur", () => { debuggerComposing = false; });
    for (const type of ["keypress", "keyup"]) {
        debugLine.addEventListener(type, event => event.stopPropagation());
    }
    debugLine.addEventListener("keydown", event => {
        event.stopPropagation();
        if (event.key !== "Enter" || event.isComposing || debuggerComposing || event.keyCode === 229) return;
        event.preventDefault();
        submitDebuggerLine(event.shiftKey);
    });
    let selectedMemoryView = 1;
    const pcgMode = document.querySelector(".debug-view");
    const debugScreens = [...document.querySelectorAll("[data-debug-screen]")].map(panel => {
        const canvas = panel.querySelector("canvas").getContext("2d", { alpha: false });
        const image = canvas.createImageData(640, 400);
        image.data.fill(255);
        const page = panel.querySelector(".debug-page");
        const screen = { panel, canvas, image, page, pageLabel: panel.querySelector(".debug-page-label"), next: 0, count: 0 };
        page.addEventListener("change", () => { screen.next = 0; });
        return screen;
    });
    pcgMode.addEventListener("change", () => { debugScreens[0].next = 0; });
    let selectedTab = 0, debugCommand = 0, paused = false;
    function selectTab(index) {
        releaseAllInput();
        setMouseCapture(false);
        selectedTab = index;
        const current = tabs[index];
        const target = Number(current.dataset.memoryView) || 0;
        if (target) {
            pcgMode.closest("label").hidden = target !== 1;
            if (target !== selectedMemoryView) debugScreens[1].panel.hidden = true;
            for (const item of debugScreens) {
                if (selectedMemoryView !== target) {
                    item.page.options.length = 0;
                    item.count = 0;
                    item.pageLabel.hidden = true;
                }
            }
            selectedMemoryView = target;
        }
        for (const item of debugScreens) item.next = 0;
        const panelId = current.getAttribute("aria-controls");
        for (const tab of tabs) {
            tab.setAttribute("aria-selected", String(tab === current));
            tab.tabIndex = tab === current ? 0 : -1;
            const panel = document.getElementById(tab.getAttribute("aria-controls"));
            panel.hidden = panel.id !== panelId;
        }
        document.getElementById(panelId).setAttribute("aria-labelledby", current.id);
    }
    for (const [index, tab] of tabs.entries()) {
        tab.addEventListener("click", () => selectTab(index));
        tab.addEventListener("keydown", event => {
            if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
            event.preventDefault();
            const next = (index + (event.key === "ArrowRight" ? 1 : tabs.length - 1)) % tabs.length;
            selectTab(next);
            tabs[next].focus();
        });
    }
    function setExecutionState(state, pc) {
        executionRate.textContent = state === "paused" ? "一時停止" : "達成率 --";
        if(state!=="running")releaseAllInput();
        mouseControlEnabled=state==="running";
        mouseCaptureButton.disabled=!mouseControlEnabled;
        document.querySelector("#screen-actions").hidden=state==="idle";
        if(!mouseControlEnabled)setMouseCapture(false);
        updateMouseCapture();
        paused = state === "paused";
        debugRun.disabled = state === "idle";
        debugStep.disabled = !paused;
        debugRun.textContent = paused ? "再開" : "停止";
        debugLine.disabled = debugSend.disabled = !paused;
        if (!paused) debuggerLine = "";
        updateStateButtons();
        updateEmmPanel();
        debugStatus.textContent = state === "idle" ? "未起動" : paused
            ? `停止中 · PC=${pc.toString(16).toUpperCase().padStart(4, "0")}h` : "実行中";
    }
    debugRun.addEventListener("click", () => {
        debugCommand = paused ? 2 : 1;
        screen.focus();
    });
    debugStep.addEventListener("click", () => { debugCommand = 3; });
    function drawDebugVideo(index, mode, bytes, palette) {
        const screen = debugScreens[index];
        const { canvas } = screen;
        const height = mode < 3 ? 328 : 400;
        if (canvas.canvas.height !== height) {
            canvas.canvas.height = height;
            screen.image = canvas.createImageData(640, height);
            screen.image.data.fill(255);
        }
        const pixels = screen.image.data;
        if (mode >= 3) {
            for (let src = 0, dst = 0; src < bytes.length; src += 3, dst += 4) {
                pixels[dst] = bytes[src];
                pixels[dst + 1] = bytes[src + 1];
                pixels[dst + 2] = bytes[src + 2];
            }
        } else {
            pixels.fill(255);
            for (let i = 0; i < pixels.length; i += 4) {
                pixels[i] = pixels[i + 1] = pixels[i + 2] = 24;
            }
            const mono = mode === 2;
            const columns = mono ? 32 : 16;
            const scale = mono ? 1 : 2;
            for (let code = 0; code < columns * columns; code++) {
                const left = 160 + code % columns * 10 * scale;
                const top = 4 + Math.floor(code / columns) * 10 * scale;
                for (let y = 0; y < 8; y++) {
                    const row = (code & 255) * 8 + y;
                    for (let x = 0; x < 8; x++) {
                        const bit = 0x80 >> x;
                        const red = (bytes[(mono ? code >> 8 : 2) * 0x800 + row] & bit) !== 0;
                        const green = mono ? red : (bytes[3 * 0x800 + row] & bit) !== 0;
                        const blue = mono ? red : (bytes[0x800 + row] & bit) !== 0;
                        const entry = ((Number(green) << 2) | (Number(red) << 1) | Number(blue)) * 3;
                        for (let dy = 0; dy < scale; dy++) for (let dx = 0; dx < scale; dx++) {
                            const offset = ((top + y * scale + dy) * 640 + left + x * scale + dx) * 4;
                            pixels[offset] = palette ? palette[entry] : red ? 255 : 0;
                            pixels[offset + 1] = palette ? palette[entry + 1] : green ? 255 : 0;
                            pixels[offset + 2] = palette ? palette[entry + 2] : blue ? 255 : 0;
                        }
                    }
                }
            }
        }
        canvas.putImageData(screen.image, 0, 0);
    }
    const masterVolume = document.querySelector("#master-volume");
    const cassetteVolume = document.querySelector("#cassette-volume");
    const mute = document.querySelector("#audio-mute");
    const tapeAudio = document.querySelector("#tape-audio");
    const tapeDataAudio = document.querySelector("#tape-data-audio");
    const tapeAudioLabel = document.querySelector("#tape-audio-label");
    const tapeDataAudioLabel = document.querySelector("#tape-data-audio-label");
    const showTapeAudio = compatibility => {
        tapeAudioLabel.hidden = Boolean(compatibility);
        tapeDataAudioLabel.hidden = !compatibility;
    };
    const saveTapeAudio = () => {
        try {
            localStorage.setItem("tape-audio", tapeAudio.value);
            localStorage.setItem("tape-data-audio", tapeDataAudio.checked ? "1" : "0");
        } catch {}
    };
    try {
        const saved = localStorage.getItem("tape-audio");
        if (["0", "1", "2"].includes(saved)) tapeAudio.value = saved;
        tapeDataAudio.checked = localStorage.getItem("tape-data-audio") === "1";
    } catch {}
    tapeAudio.addEventListener("change", saveTapeAudio);
    tapeDataAudio.addEventListener("change", saveTapeAudio);
    let muted = false;
    for (const slider of [masterVolume, cassetteVolume]) {
        const update = () => { slider.nextElementSibling.value = `${slider.value}%`; };
        slider.addEventListener("input", update);
        update();
    }
    mute.addEventListener("click", () => {
        muted = !muted;
        mute.setAttribute("aria-pressed", String(muted));
        mute.textContent = muted ? "ミュート解除" : "ミュート";
    });
    const setup = document.querySelector("#setup");
    const runningBootMode = document.querySelector("#running-boot-mode");
    const machineNames = ["MZ-2500", "MZ-2000", "MZ-80B"];
    const crtMode = document.querySelector("#crt-mode");
    const compatBootTarget = document.querySelector("#compat-boot-target");
    let compatBootSupported=false, compatBootRequest=0;
    try { const saved=localStorage.getItem("compat-boot-target"); if(["0","1","2","3"].includes(saved))compatBootTarget.value=saved; } catch {}
    const saveCompatBootTarget=()=>{try{localStorage.setItem("compat-boot-target",compatBootTarget.value);}catch{}};
    compatBootTarget.addEventListener("change",saveCompatBootTarget);
    const supportsCompatBoot=revision=>{
        const legacy=/^IPL_COMPAT r([0-9]+)$/.exec(revision||"");
        if(legacy)return Number(legacy[1])>=632;
        const binary=/^IPL_COMPAT ([0-9]+)\.([0-9]+)\.([0-9]+)$/.exec(revision||"");
        return !!binary && (Number(binary[1])>0 || Number(binary[2])>1 || (Number(binary[2])===1&&Number(binary[3])>=632));
    };
    const bootHeld=new Set();
    document.addEventListener("keydown",event=>{if(["KeyH","Space","KeyF"].includes(event.code))bootHeld.add(event.code);},true);
    document.addEventListener("keyup",event=>bootHeld.delete(event.code),true);
    window.addEventListener("blur",()=>bootHeld.clear());
    try { crtMode.value = localStorage.getItem("crt-15khz") === "1" ? "1" : "0"; } catch {}
    const saveCrtMode = () => { try { localStorage.setItem("crt-15khz", crtMode.value); } catch {} };
    crtMode.addEventListener("change", saveCrtMode);
    const bootMode = document.querySelector("#boot-mode");
    const virtual16 = document.querySelector("#virtual16");
    try { virtual16.checked = localStorage.getItem("crt-16mhz") === "1"; } catch {}
    function syncVirtual16() {
        const available = Number(bootMode.value) !== 0;
        document.querySelector("#virtual16-row").hidden = !available;
        virtual16.disabled = !available;
        crtMode.disabled = available && virtual16.checked;
        crtMode.closest("label").hidden = crtMode.disabled;
        document.querySelector("#crt-fixed").hidden = !crtMode.disabled;
    }
    function saveVirtual16() {
        try { localStorage.setItem("crt-16mhz", virtual16.checked ? "1" : "0"); } catch {}
        syncVirtual16();
    }
    virtual16.addEventListener("change", saveVirtual16);
    let activeBootMode = 0;
    let activeCrtMode = 0;
    function renderBootMode() {
        syncVirtual16();
        const selectedMode = Number(bootMode.value);
        const nextMode = selectedMode === activeBootMode ? "" : `（次回IPL: ${machineNames[selectedMode]}）`;
        runningBootMode.textContent = `起動モード ${machineNames[activeBootMode]}${nextMode} / ${activeCrtMode === 2 ? "CRTC 16MHzモード" : activeCrtMode ? "CRT L (15kHz)" : "CRT H (24kHz)"}`;
    }
    function showMachineMode(mode, crt = Number(crtMode.value)) {
        activeBootMode = mode;
        activeCrtMode = crt;
        renderBootMode();
        updateEmmPanel();
    }
    function setBootMode(mode) {
        bootMode.value = String(mode);
        renderBootMode();
        try { localStorage.setItem("boot-mode", bootMode.value); } catch {}
    }
    try {
        const saved = localStorage.getItem("boot-mode");
        if (["0", "1", "2"].includes(saved)) bootMode.value = saved;
    } catch {}
    syncVirtual16();
    bootMode.addEventListener("change", () => {
        setBootMode(bootMode.value);
        updateStart();
    });
    const emmExpansion = document.querySelector("#emm-expansion");
    emmExpansion.addEventListener("change", updateStart);
    const start = document.querySelector("#start");
    const status = document.querySelector("#status");
    const mount = document.querySelector("#mount");
    const slot = document.querySelector("#media-slot");
    const mediaFile = document.querySelector("#media-file");
    const chooseMedia = document.querySelector("#choose-media");
    const mountedMedia = document.querySelectorAll("[data-mounted-slot]");
    const iplReset = document.querySelector("#ipl-reset");
    const iplOnceDialog=document.querySelector("#ipl-once-dialog");
    let iplPressTimer, suppressIplClick=false;
    const showIplOnce=()=>{if(running&&compatBootSupported&&!pending&&!savingMedia&&!iplOnceDialog.open)iplOnceDialog.showModal();};
    iplReset.addEventListener("contextmenu",event=>{event.preventDefault();showIplOnce();});
    iplReset.addEventListener("keydown",event=>{if(event.key==="ContextMenu"||(event.key==="F10"&&event.shiftKey)){event.preventDefault();showIplOnce();}});
    iplReset.addEventListener("pointerdown",event=>{
        if(event.pointerType==="mouse"||!compatBootSupported)return;
        clearTimeout(iplPressTimer);
        iplPressTimer=setTimeout(()=>{suppressIplClick=true;showIplOnce();},500);
    });
    const releaseIplPress=()=>{clearTimeout(iplPressTimer);setTimeout(()=>{suppressIplClick=false;},0);};
    for(const type of ["pointerup","pointercancel","pointerleave"])iplReset.addEventListener(type,releaseIplPress);
    iplReset.addEventListener("click",event=>{if(suppressIplClick){event.preventDefault();event.stopImmediatePropagation();suppressIplClick=false;}},true);
    for(const button of iplOnceDialog.querySelectorAll("[data-ipl-once]"))button.addEventListener("click",()=>{
        if(!running||!compatBootSupported||pending||savingMedia)return;
        compatBootRequest=Number(button.dataset.iplOnce)+1;
        if(paused)debugCommand=2;
        iplOnceDialog.close();screen.focus();
    });
    const returnSetup = document.querySelector("#return-setup");
    returnSetup.addEventListener("click",()=>setMouseCapture(false),true);
    let automaticAudioRetry = false;
    let gestureAudioRetry = false;
    let audioSuspendPending = false;

    function recoverWebAudio(fromInput) {
        const audio = window.Module?.SDL2?.audioContext;
        if (document.hidden || !audio || audio.state === "closed" || audioSuspendPending) return;
        if (fromInput ? !gestureAudioRetry : !automaticAudioRetry) return;
        if (fromInput) gestureAudioRetry = false;
        else automaticAudioRetry = false;

        // A pending resume must not prevent the one gesture-driven cycle.
        audioSuspendPending = true;
        void audio.suspend().catch(() => {}).then(() => {
            audioSuspendPending = false;
            if (!document.hidden) return audio.resume();
        }).catch(() => {});
    }
    document.addEventListener("visibilitychange", () => {
        if (document.hidden) {
            automaticAudioRetry = true;
            gestureAudioRetry = true;
        } else {
            recoverWebAudio(false);
        }
    });
    window.addEventListener("pageshow", () => recoverWebAudio(false));
    window.addEventListener("focus", () => recoverWebAudio(false));
    document.addEventListener("pointerup", () => recoverWebAudio(true), { capture: true, passive: true });
    document.addEventListener("keydown", event => {
        if (!event.repeat) recoverWebAudio(true);
    }, { capture: true });
    const highlightKeyboard = document.querySelector("#highlight-keyboard");
    const highlightGamepad = document.querySelector("#highlight-gamepad");
    const mobileHighlight = window.matchMedia("(max-width: 560px), (max-width: 950px) and (pointer: coarse)");
    const padKeys = document.querySelectorAll("[data-joy-mask]");
    const joyPort = document.querySelector("#joy-port");
    const padDockToggle = document.querySelector("#pad-dock-toggle");
    const gamepad = padDockToggle.parentElement;
    const padButtons = gamepad.querySelector(".gamepad-buttons");
    const dockKeyboard = document.querySelector("#keyboard");
    const dockViewport = window.matchMedia("(max-width: 560px) and (orientation: portrait)");
    const tabletViewport = window.matchMedia("(min-width: 600px) and (min-height: 600px)");
    const coarsePointer = window.matchMedia("(any-pointer: coarse)");
    let tabletLayoutEnabled=false;
    try{tabletLayoutEnabled=localStorage.getItem("tablet-layout")==="on";}catch{}
    const tabletLayoutToggle=document.querySelector("#tablet-layout-toggle");
    const tabletEligible = () => tabletViewport.matches && tabletLayoutEnabled;
    tabletLayoutToggle.addEventListener("change",()=>{
        tabletLayoutEnabled=tabletLayoutToggle.checked;
        try{localStorage.setItem("tablet-layout",tabletLayoutEnabled?"on":"off");}catch{}
        updatePadPlacement();
    });
    const canDock = () => dockViewport.matches || tabletEligible();
    const inputDock = document.createElement("div");
    inputDock.className = "input-dock";
    inputDock.hidden = true;
    const dockSwitch = document.createElement("div");
    dockSwitch.className = "input-dock-switch";
    dockSwitch.setAttribute("role", "group");
    dockSwitch.setAttribute("aria-label", "画面下に固定する操作");
    const dockModes = new Map();
    for (const [mode, label] of [["pad", "ジョイパッド"], ["keyboard", "キーボード"], ["off", "固定解除"]]) {
        const button = document.createElement("button");
        button.type = "button";
        button.textContent = label;
        if (mode !== "off") button.setAttribute("aria-pressed", "false");
        button.addEventListener("click", () => {
            setInputDock(mode);
            if (mode === "off") padDockToggle.focus({ preventScroll: true });
        });
        dockModes.set(mode, button);
        dockSwitch.append(button);
    }
    const dockTypingArea = document.createElement("div");
    dockTypingArea.className = "dock-typing-area";
    const phoneNumericControls = document.createElement("div");
    phoneNumericControls.className = "phone-numeric-controls";
    dockTypingArea.append(phoneNumericControls);
    function syncPhoneNumeric() {
        const active = dockViewport.matches && dockNumeric && dockMode === "keyboard";
        dockTypingArea.classList.toggle("phone-numeric-mode", active);
        for (const code of ["Pause", "Backspace", "ShiftLeft", "ControlLeft", "KeyX", "KeyY", "Space"]) {
            const key = dockKeyboard.querySelector(`[data-code="${code}"]`);
            if (!key) continue;
            if (active) {
                if (!key.phoneNumericHome) { key.phoneNumericHome = document.createComment(code + " home"); key.before(key.phoneNumericHome); }
                phoneNumericControls.append(key);
            } else if (key.phoneNumericHome?.parentNode) {
                key.phoneNumericHome.after(key);
                key.phoneNumericHome.remove();
                key.phoneNumericHome = null;
            }
        }
    }
    const numericHome = document.createComment("numeric keyboard home");
    let dockNumeric = false;
    const dockNumericToggle = document.createElement("button");
    dockNumericToggle.type = "button";
    dockNumericToggle.textContent = "テンキー";
    dockNumericToggle.setAttribute("aria-pressed", "false");
    dockNumericToggle.hidden = true;
    dockNumericToggle.addEventListener("click", () => setDockNumeric(!dockNumeric));
    dockSwitch.insertBefore(dockNumericToggle,dockModes.get("off"));
    const dockCursorRow = document.createElement("div");
    dockCursorRow.className = "dock-cursor-row";
    dockCursorRow.setAttribute("role", "group");
    dockCursorRow.setAttribute("aria-label", "カーソルキー");
    dockCursorRow.hidden = true;
    const dockCursorKeys = [];
    inputDock.append(dockSwitch, dockCursorRow);
    inputDock.addEventListener("click", event => {
        if (running && event.target instanceof Element && event.target.closest("button"))
            screen.focus({ preventScroll:true });
    });
    dockKeyboard.append(inputDock);
    const dockMouseToggle=document.createElement("button");dockMouseToggle.type="button";dockMouseToggle.id="dock-mouse-toggle";
    dockMouseToggle.addEventListener("click",()=>setTouchMouse(!touchMouse));
    const dockMousePanel=document.createElement("div");dockMousePanel.className="dock-mouse-panel";
    const syncDockMouse=()=>{
        dockMouseToggle.textContent=touchMouse?"マウス解除":"マウス操作";
        dockMouseToggle.disabled=!mouseControlEnabled;dockMouseToggle.setAttribute("aria-pressed",String(touchMouse));
        dockMouseToggle.title="画面に触れて移動。左右ボタンは触れている間だけ押下します。";
    };
    document.addEventListener("touchmousechange",syncDockMouse);
    dockMousePanel.append(createMouseButton(1,"マウス左",true),createMouseButton(2,"マウス右",true));
    const dockMouseTools=document.createElement("div");dockMouseTools.className="dock-mouse-tools";dockMouseTools.append(dockMousePanel,dockMouseToggle);dockSwitch.prepend(dockMouseTools);syncDockMouse();syncMouseButtons();
    let dockMode = "off";
    function setInputDock(mode) {
        if (mode === dockMode) return;
        releaseAllInput();
        const mainKeyboard = dockKeyboard.querySelector(".keyboard-block:not(.numeric-block)");
        if (dockMode === "pad") {
            if (dockViewport.matches) dockKeyboard.prepend(padButtons);
            else gamepad.append(padButtons);
        }
        if (dockMode === "keyboard") {
            setDockNumeric(false);
            const numericKeyboard = dockKeyboard.querySelector(".numeric-block");
            dockKeyboard.insertBefore(mainKeyboard, numericKeyboard);
        }
        dockMode = mode;
        inputDock.hidden = mode === "off";
        document.body.classList.toggle("controls-docked", mode !== "off");
        if (mode === "pad") inputDock.append(padButtons);
        if (mode === "keyboard") {
            dockTypingArea.append(mainKeyboard);
            inputDock.append(dockTypingArea, dockCursorRow);
        }
        dockTypingArea.hidden = mode !== "keyboard";
        dockNumericToggle.hidden = mode !== "keyboard";
        placeDockCursors();
        dockCursorRow.hidden = mode !== "keyboard";
        for (const name of ["pad", "keyboard"])
            dockModes.get(name).setAttribute("aria-pressed", String(name === mode));
        padDockToggle.hidden = mode !== "off";
        updateTabletDockLayout();
        if (mode !== "off" && tabletEligible()) window.scrollTo(0, 0);
    }
    function placeDockCursors() {
        for (const {key,placeholder} of dockCursorKeys) {
            if (dockMode === "keyboard" && !dockNumeric) dockCursorRow.append(key);
            else placeholder.after(key);
        }
    }
    function setDockNumeric(enabled) {
        releaseAllInput();
        const numeric = dockKeyboard.querySelector(".numeric-block");
        if (!numeric) return;
        dockNumeric = Boolean(enabled && dockMode === "keyboard");
        if (!numericHome.parentNode) numeric.before(numericHome);
        if (dockNumeric) dockTypingArea.append(numeric);
        else numericHome.after(numeric);
        dockTypingArea.classList.toggle("numeric-mode", dockNumeric);
        dockNumericToggle.setAttribute("aria-pressed", String(dockNumeric));
        for (const key of dockTypingArea.querySelectorAll(".dock-masked-key")) key.classList.remove("dock-masked-key");
        placeDockCursors();
        syncPhoneNumeric();
        if (dockNumeric) requestAnimationFrame(updateNumericMask);
    }
    function updateNumericMask() {
        if (!dockNumeric || dockMode !== "keyboard" || dockTypingArea.classList.contains("phone-numeric-mode")) return;
        const main = dockTypingArea.querySelector(".keyboard-block:not(.numeric-block)");
        const box = main.getBoundingClientRect();
        const space = main.querySelector(".space-key").getBoundingClientRect();
        const width = Math.max(0, Math.min(box.width * .26, box.right - space.right - 4));
        dockTypingArea.style.setProperty("--numeric-width", `${width}px`);
        const edge = box.right - width;
        for (const key of main.querySelectorAll("button"))
            key.classList.toggle("dock-masked-key", !key.classList.contains("space-key") && key.getBoundingClientRect().right > edge);
    }
    padDockToggle.textContent = "操作を画面下に固定";
    padDockToggle.removeAttribute("aria-pressed");
    padDockToggle.addEventListener("click", () => {
        setInputDock("pad");
        if (running) screen.focus({ preventScroll:true });
        else dockModes.get("pad").focus({ preventScroll:true });
    });
    const joyReadStatus = document.querySelector("#joy-read-status");
    const joyTrace = document.querySelector("#joy-trace");
    const highlightLabel = highlightGamepad.closest("label");
    const mobilePadSettings = document.createElement("div");
    mobilePadSettings.className = "mobile-pad-settings";
    const mobilePadToolbar = document.createElement("div");
    mobilePadToolbar.className = "mobile-pad-toolbar";
    function updatePadPlacement() {
        const phoneTitle = dockViewport.matches && supportsTouch();
        document.body.classList.toggle("phone-title-below", phoneTitle);
        const heading = document.querySelector("h1");
        if (phoneTitle) screen.after(heading);
        else document.querySelector("main").before(heading);
        document.querySelector("#tablet-layout-control").hidden=!tabletViewport.matches;
        tabletLayoutToggle.checked=tabletLayoutEnabled;
        document.body.classList.toggle("tablet-eligible", tabletEligible());
        if (dockViewport.matches) {
            touchMouseToggle.hidden = true;
            if (phoneTitle) heading.append(padDockToggle);
            else mobilePadToolbar.append(padDockToggle);
            mobilePadToolbar.append(joyPort, highlightLabel);
            mobilePadSettings.append(mobilePadToolbar, joyReadStatus);
            if (dockMode !== "pad") dockKeyboard.prepend(padButtons);
            dockKeyboard.prepend(mobilePadSettings);
        } else {
            touchMouseToggle.hidden = true;
            if (!tabletEligible()) setInputDock("off");
            if (joyPort.parentElement !== dockSwitch || dockMode === "off") gamepad.prepend(joyPort);
            gamepad.before(padDockToggle,touchMouseTools);
            if (dockMode !== "pad") gamepad.append(padButtons);
            joyTrace.before(highlightLabel, joyReadStatus);
            mobilePadSettings.remove();
        }
        updateTabletDockLayout();
        syncPhoneNumeric();
        if (dockNumeric) requestAnimationFrame(updateNumericMask);
    }
    function updateTabletDockLayout() {
        const active = tabletEligible() && dockMode !== "off" && !document.querySelector("#panel-controls").hidden;
        document.body.classList.toggle("tablet-docked", active);
        document.body.style.setProperty("--tablet-viewport-height", `${window.visualViewport?.height ?? innerHeight}px`);
        if (active && joyPort.parentElement !== dockSwitch) dockSwitch.append(joyPort);
        else if (!active) {
            if (dockViewport.matches && joyPort.parentElement !== mobilePadToolbar) mobilePadToolbar.append(joyPort);
            else if (!dockViewport.matches && joyPort.parentElement !== gamepad) gamepad.prepend(joyPort);
        }
    }
    new MutationObserver(updateTabletDockLayout).observe(document.querySelector("#panel-controls"), {attributes:true,attributeFilter:["hidden"]});
    window.addEventListener("resize", updatePadPlacement);
    window.visualViewport?.addEventListener("resize", updateTabletDockLayout);
    coarsePointer.addEventListener("change", updatePadPlacement);
    dockViewport.addEventListener("change", updatePadPlacement);
    updatePadPlacement();
    new ResizeObserver(() => {
        document.body.style.setProperty("--dock-height", inputDock.offsetHeight + "px");
        if (dockNumeric) requestAnimationFrame(updateNumericMask);
    }).observe(inputDock);
    if (new URLSearchParams(window.location.search).has("joytrace")) joyTrace.hidden = false;
    const joyTraceLines = [];
    let guestJoyReads = 0;
    function showJoyReads() {
        const result = guestJoyReads >> (Number(joyPort.value) * 4);
        const buttons = [result & 2 ? "A" : "", result & 4 ? "B" : ""].filter(Boolean).join("・");
        joyReadStatus.textContent = result & 1
            ? `MZ側の読取あり ／ 検出 ${buttons || "なし"}`
            : "MZ側の読取なし";
    }
    const heldPadKeys = new Map();
    const triggerFrames = new Map();
    let padTaps = 0;
    let guestPads = 0;
    function tapPad(mask) {
        if (mask === 16 || mask === 32) triggerFrames.set(mask, 3);
        else padTaps |= mask;
    }
    function showPad() {
        const physical = (mobileHighlight.matches || highlightGamepad.checked) ? guestPads >> (Number(joyPort.value) * 6) : 0;
        const buttons = physical | padTaps;
        for (const key of padKeys) {
            const mask = Number(key.dataset.joyMask);
            key.toggleAttribute("data-pressed", Boolean(buttons & mask) || triggerFrames.has(mask)
                || [...heldPadKeys.values()].includes(mask));
        }
    }
    for (const key of padKeys) {
        const mask = Number(key.dataset.joyMask);
        key.addEventListener("contextmenu", event => event.preventDefault());
        key.addEventListener("pointerdown", event => {
            if (!running || event.button !== 0) return;
            event.preventDefault();
            screen.focus();
            key.setPointerCapture(event.pointerId);
            heldPadKeys.set(event.pointerId, mask);
            tapPad(mask);
            showPad();
        });
        key.addEventListener("lostpointercapture", event => {
            heldPadKeys.delete(event.pointerId);
            showPad();
        });
        key.addEventListener("click", event => {
            if (running && event.detail === 0) {
                tapPad(mask);
                screen.focus();
                showPad();
            }
        });
    }
    function clearPad() {
        heldPadKeys.clear();
        triggerFrames.clear();
        padTaps = 0;
        showPad();
    }
    joyPort.addEventListener("change", clearPad);
    joyPort.addEventListener("change", showJoyReads);
    window.addEventListener("blur", clearPad);
    const keyboard = document.querySelector("#keyboard");
    document.addEventListener("contextmenu", event => {
        if (event.target instanceof Element && event.target.closest(".pad-key, .input-dock button, .touch-mouse-tools button")) event.preventDefault();
    });
    const keyboardRows = [
        [[["Backquote", "Lang5", "F13"], "アルゴ"], ...Array.from({ length: 5 }, (_, i) => [`F${i + 1}`, `F${i + 1}`]), [], ...Array.from({ length: 5 }, (_, i) => [`F${i + 6}`, `F${i + 6}`]), [["F11", "Help"], "HELP"], [], ["F12", "COPY"], [["Pause", "End", "F14", "Cancel"], "BREAK"]],
        [["Escape", "ESC", "wide-key"], ...Array.from("1234567890", key => [`Digit${key}`, key]), ["Minus", "−"], ["Equal", "^"], ["IntlYen", "¥"], ["Backspace", "⇦"]],
        [["Tab", "TAB", "wide-key"], ...Array.from("QWERTYUIOP", key => [`Key${key}`, key]), ["BracketLeft", "@"], ["BracketRight", "["], ["Enter", "↵", "main-return"]],
        [[["ControlLeft", "ControlRight"], "CTRL"], ["CapsLock", "LOCK"], ...Array.from("ASDFGHJKL", key => [`Key${key}`, key]), ["Semicolon", ";"], ["Quote", ":"], ["Backslash", "]"]],
        [["ShiftLeft", "SHIFT", "wide-key"], ...Array.from("ZXCVBNM", key => [`Key${key}`, key]), ["Comma", ","], ["Period", "."], ["Slash", "/"], ["IntlRo", "_"], ["ShiftRight", "SHIFT", "wide-key"]],
        [[["AltLeft", "AltRight"], "GRAPH"], ["NonConvert", "無変換", "wide-key"], ["Space", "SPACE", "space-key"], ["Convert", "変換"], [["KanaMode", "Lang3", "Lang4"], "カナ"]],
    ];
    const numericRows = [
        [[["Delete", "Insert"], "INST/DEL"], ["ArrowUp", "↑"], ["Home", "CLR/HOME"], ["NumpadMultiply", "*"]],
        [["ArrowLeft", "←"], ["ArrowDown", "↓"], ["ArrowRight", "→"], ["NumpadDivide", "/"]],
        [["Numpad7", "7"], ["Numpad8", "8"], ["Numpad9", "9"], ["NumpadAdd", "+"]],
        [["Numpad4", "4"], ["Numpad5", "5"], ["Numpad6", "6"], ["NumpadSubtract", "−"]],
        [["Numpad1", "1"], ["Numpad2", "2"], ["Numpad3", "3"], ["NumpadEnter", "↵", "numeric-return"]],
        [["Numpad0", "0"], ["NumpadComma", ","], ["NumpadDecimal", "."]],
    ];
    const keyboardKeys = new Map();
    const physicalKeys = new Set();
    const pressedKeytops = new Map();
    const keyTransitions = [];
    const sampledKeys = new Set();
    // IOCS must see both edges of Kana, even for a single-frame tap.
    let graphDown = false;
    let graphHoldFrames = 0;
    let kanaHoldFrames = 0;
    const guestWebKeys = new Set();
    let flickEnabled = dockViewport.matches;
    let flickInput = null;
    const flickPreview = document.createElement("div");
    flickPreview.className = "key-flick-preview";
    flickPreview.hidden = true;
    flickPreview.setAttribute("aria-hidden", "true");
    document.body.append(flickPreview);
    const flickToggle = document.createElement("button");
    flickToggle.type = "button";
    flickToggle.id = "keyboard-flick-toggle";
    flickToggle.textContent = flickEnabled ? "フリック ON" : "フリック OFF";
    flickToggle.setAttribute("aria-pressed", String(flickEnabled));
    flickToggle.title = "キーに触れ、上下左右へ滑らせて近隣キーを選択。離すと入力します。";
    flickToggle.addEventListener("click", () => {
        cancelFlick();
        flickEnabled = !flickEnabled;
        flickToggle.textContent = flickEnabled ? "フリック ON" : "フリック OFF";
        flickToggle.setAttribute("aria-pressed", String(flickEnabled));
    });
    dockSwitch.insertBefore(flickToggle, dockNumericToggle);
    document.body.classList.toggle("touch-keyboard", supportsTouch());
    const inlineFlickToggle = document.createElement("button");
    inlineFlickToggle.type = "button";
    inlineFlickToggle.className = "keyboard-flick-inline";
    inlineFlickToggle.textContent = flickToggle.textContent;
    inlineFlickToggle.setAttribute("aria-pressed", String(flickEnabled));
    inlineFlickToggle.addEventListener("click", () => flickToggle.click());
    flickToggle.addEventListener("click", () => {
        inlineFlickToggle.textContent = flickToggle.textContent;
        inlineFlickToggle.setAttribute("aria-pressed", String(flickEnabled));
    });
    dockKeyboard.after(inlineFlickToggle);
    function cancelFlick() {
        const current = flickInput;
        flickInput = null;
        flickPreview.hidden = true;
        if (current) {
            current.key.removeAttribute("data-flicking");
            try { current.key.releasePointerCapture(current.id); } catch {}
        }
    }
    function startFlick(key, event) {
        if (flickInput) return;
        const box = key.getBoundingClientRect();
        const x = box.x + box.width / 2, y = box.y + box.height / 2;
        const options = { center:key };
        const scores = {};
        for (const item of key.closest(".keyboard-block").querySelectorAll("button")) {
            if (item === key || modifierCode(item) || item.closest(".function-row")) continue;
            const rect = item.getBoundingClientRect();
            if (!rect.width || !rect.height || getComputedStyle(item).visibility === "hidden") continue;
            const dx = rect.x + rect.width / 2 - x, dy = rect.y + rect.height / 2 - y;
            const direction = Math.abs(dx) > Math.abs(dy) ? (dx < 0 ? "left" : "right") : (dy < 0 ? "up" : "down");
            const score = Math.hypot(dx, dy);
            if (scores[direction] === undefined || score < scores[direction]) { scores[direction] = score; options[direction] = item; }
        }
        flickInput = { key, id:event.pointerId, x:event.clientX, y:event.clientY, options, selected:"center" };
        key.setAttribute("data-flicking", "");
        key.setPointerCapture(event.pointerId);
        flickPreview.replaceChildren();
        for (const direction of ["up", "left", "center", "right", "down"]) {
            const cell = document.createElement("span");
            cell.dataset.direction = direction;
            const item = options[direction];
            cell.textContent = item ? (item.innerText.trim() || item.getAttribute("aria-label")) : "";
            cell.className = "flick-" + direction;
            cell.toggleAttribute("data-selected", direction === "center");
            flickPreview.append(cell);
        }
        flickPreview.style.left = `${Math.max(8, Math.min(innerWidth - 166, event.clientX - 75))}px`;
        flickPreview.style.top = `${Math.max(8, Math.min(innerHeight - 146, event.clientY - 156))}px`;
        flickPreview.hidden = false;
    }
    function moveFlick(event) {
        if (!flickInput || event.pointerId !== flickInput.id) return;
        event.preventDefault();
        const dx = event.clientX - flickInput.x, dy = event.clientY - flickInput.y;
        const direction = Math.hypot(dx,dy) < 18 ? "center" : Math.abs(dx) > Math.abs(dy)
            ? (dx < 0 ? "left" : "right") : (dy < 0 ? "up" : "down");
        flickInput.selected = flickInput.options[direction] ? direction : "center";
        for (const cell of flickPreview.children) cell.toggleAttribute("data-selected", cell.dataset.direction === flickInput.selected);
    }
    function finishFlick(event) {
        if (!flickInput || event.pointerId !== flickInput.id) return;
        moveFlick(event);
        const center = flickInput.selected === "center";
        const key = flickInput.options[flickInput.selected];
        cancelFlick();
        const scan = scancodes[key.codes[0]];
        // Zero ends one guest input sample. Keep the center tap down for
        // three samples, then leave a distinct up sample before another tap.
        if (center) keyTransitions.push(scan, 0, 0, 0, -scan, 0);
        else keyTransitions.push(scan, -scan);
    }
    const latchedModifiers = new Set();
    const phoneModifiers = () => coarsePointer.matches && Math.min(innerWidth, innerHeight) <= 560;
    const modifierCode = key => key.codes.some(code => code.startsWith("Shift")) ? "ShiftLeft"
        : key.codes.includes("ControlLeft") ? "ControlLeft" : null;
    function toggleModifier(key) {
        const code = modifierCode(key);
        const down = !latchedModifiers.has(code);
        if (down) latchedModifiers.add(code); else latchedModifiers.delete(code);
        keyTransitions.push((down ? 1 : -1) * scancodes[code]);
        for (const item of new Set(keyboardKeys.values())) showKeytop(item);
        refreshShiftLabels();
    }
    const shiftedLabels = {
        Digit1:"!", Digit2:'"', Digit3:"#", Digit4:"$", Digit5:"%", Digit6:"&",
        Digit7:"'", Digit8:"(", Digit9:")", Minus:"=", Equal:"~", IntlYen:"|",
        BracketLeft:"`", BracketRight:"{", Semicolon:"+", Quote:"*", Backslash:"}",
        Comma:"<", Period:">", Slash:"?", Numpad0:"A", Numpad1:"B", Numpad2:"C",
        Numpad3:"D", Numpad4:"E", Numpad5:"F", Delete:"INST", Home:"CLR",
    };
    function refreshShiftLabels() {
        const shifted = latchedModifiers.has("ShiftLeft") || physicalKeys.has("ShiftLeft") || physicalKeys.has("ShiftRight")
            || [...pressedKeytops.values()].some(key => key.codes.some(code => code.startsWith("Shift")));
        for (const key of new Set(keyboardKeys.values())) {
            const code = key.codes[0];
            const label = shiftedLabels[code] ?? (/^Key[A-Z]$/.test(code) ? code.slice(3).toLowerCase() : undefined);
            if (label === undefined) continue;
            if (shifted) key.textContent = label; else key.innerHTML = key.normalMarkup;
        }
    }
    function releaseKeyPointer(pointerId) {
        const key = pressedKeytops.get(pointerId);
        if (!key) return;
        pressedKeytops.delete(pointerId);
        if (![...pressedKeytops.values()].includes(key)) keyTransitions.push(-scancodes[key.codes[0]]);
        try { if (key.hasPointerCapture(pointerId)) key.releasePointerCapture(pointerId); } catch {}
        showKeytop(key);
        refreshShiftLabels();
    }
    function releaseAllInput() {
        graphDown = false;
        cancelFlick();
        const releases = new Set([...guestWebKeys, ...keyTransitions.filter(Boolean).map(Math.abs)]);
        for (const key of pressedKeytops.values()) releases.add(scancodes[key.codes[0]]);
        for (const code of latchedModifiers) releases.add(scancodes[code]);
        latchedModifiers.clear();
        const captures = [...pressedKeytops];
        pressedKeytops.clear(); physicalKeys.clear(); keyTransitions.length = 0; kanaHoldFrames = graphHoldFrames = 0; sampledKeys.clear();
        for (const scan of releases) keyTransitions.push(-scan);
        for (const [id,key] of captures) try { if (key.hasPointerCapture(id)) key.releasePointerCapture(id); } catch {}
        for (const key of new Set(keyboardKeys.values())) showKeytop(key);
        refreshShiftLabels();
        clearPad();
    }
    document.addEventListener("pointerup", finishFlick, true);
    document.addEventListener("pointerup", e => {releaseKeyPointer(e.pointerId);heldPadKeys.delete(e.pointerId);showPad();}, true);
    document.addEventListener("pointercancel", e => {releaseKeyPointer(e.pointerId);heldPadKeys.delete(e.pointerId);showPad();}, true);
    document.addEventListener("touchcancel", releaseAllInput, {passive:true});
    document.addEventListener("visibilitychange", () => {if(document.hidden)releaseAllInput();});
    window.addEventListener("pagehide", releaseAllInput);
    document.addEventListener("workspaceviewchange", event => {
        if(event.detail.view!=="emulator"){releaseAllInput();setMouseCapture(false);}
        else if(running)screen.focus({preventScroll:true});
    });
    window.addEventListener("orientationchange", releaseAllInput);
    // SDL scancodes use USB HID positions. JIS keys use SDL's international codes.
    const scancodes = {
        Enter: 40, Escape: 41, Backspace: 42, Tab: 43, Space: 44, Minus: 45,
        Equal: 46, BracketLeft: 47, BracketRight: 48, Backslash: 49, Semicolon: 51,
        Quote: 52, Backquote: 53, Comma: 54, Period: 55, Slash: 56, CapsLock: 57,
        Pause: 72, Home: 74, Delete: 76, ArrowRight: 79, ArrowLeft: 80,
        ArrowDown: 81, ArrowUp: 82, NumpadDivide: 84, NumpadMultiply: 85,
        NumpadSubtract: 86, NumpadAdd: 87, NumpadEnter: 88, Numpad0: 98,
        NumpadDecimal: 99, NumpadComma: 133, IntlRo: 135, KanaMode: 136, IntlYen: 137,
        Convert: 138, NonConvert: 139,
        ControlLeft: 224, ShiftLeft: 225, AltLeft: 226, ShiftRight: 229,
    };
    Array.from("ABCDEFGHIJKLMNOPQRSTUVWXYZ").forEach((key, i) => { scancodes[`Key${key}`] = 4 + i; });
    Array.from("1234567890").forEach((key, i) => { scancodes[`Digit${key}`] = 30 + i; });
    for (let i = 1; i <= 12; i++) scancodes[`F${i}`] = 57 + i;
    for (let i = 1; i <= 9; i++) scancodes[`Numpad${i}`] = 88 + i;
    function showKeytop(key) {
        key.toggleAttribute("data-pressed", ((mobileHighlight.matches || highlightKeyboard.checked) && key.codes.some(code => physicalKeys.has(code)))
            || [...pressedKeytops.values()].includes(key) || latchedModifiers.has(modifierCode(key)));
        if (modifierCode(key)) key.setAttribute("aria-pressed", String(key.hasAttribute("data-pressed")));
    }
    for (const rows of [keyboardRows, numericRows]) {
      const block = document.createElement("div");
      block.className = "keyboard-block";
      if (rows === numericRows) block.classList.add("numeric-block");
      for (const keys of rows) {
        const row = document.createElement("div");
        row.className = "keyboard-row";
        if (keys === keyboardRows[0]) row.classList.add("function-row");
        if (keys === keyboardRows[2] || keys === keyboardRows[3]) row.classList.add("return-row");
        if (keys === keyboardRows[5]) row.classList.add("space-row");
        for (const [code, label, width = ""] of keys) {
            if (!code) {
                const gap = document.createElement("span");
                gap.className = "key-gap";
                row.append(gap);
                continue;
            }
            const key = document.createElement("button");
            key.type = "button";
            key.className = `pad-key ${width}`;
            key.textContent = label;
            if (["HELP", "CTRL", "LOCK", "GRAPH"].includes(label))
                key.classList.add("dock-small-key-label");
            if (["INST/DEL", "CLR/HOME", "COPY", "BREAK"].includes(label)) {
                key.textContent = "";
                const caption = document.createElement("span");
                caption.className = "small-key-label";
                if (label.includes("/")) {
                    const [top, bottom] = label.split("/");
                    key.setAttribute("aria-label", label);
                    caption.append(top, document.createElement("br"), bottom);
                } else {
                    caption.textContent = label;
                }
                key.append(caption);
            }
            if (label === "アルゴ") {
                key.textContent = "";
                key.setAttribute("aria-label", label);
                key.title = label;
                const ship = document.createElement("span");
                ship.className = "algo-ship";
                key.append(ship);
            }
            key.codes = [code].flat();
            key.normalMarkup = key.innerHTML;
            key.dataset.code = key.codes[0];
            const scan = scancodes[key.codes[0]];
            key.addEventListener("pointerdown", event => {
                if (!running || event.button !== 0) return;
                event.preventDefault();
                screen.focus();
                if (phoneModifiers() && event.pointerType !== "mouse" && modifierCode(key)) {
                    toggleModifier(key);
                    return;
                }
                if (flickEnabled && dockMode === "keyboard" && event.pointerType === "touch" && !modifierCode(key)
                    && key.closest(".keyboard-block:not(.numeric-block)") && !key.closest(".function-row")) {
                    startFlick(key, event);
                    return;
                }
                key.setPointerCapture(event.pointerId);
                if (![...pressedKeytops.values()].includes(key)) keyTransitions.push(scan);
                pressedKeytops.set(event.pointerId, key);
                showKeytop(key);
                refreshShiftLabels();
            });
            if (rows === keyboardRows) {
                key.addEventListener("pointermove", moveFlick);

                key.addEventListener("pointercancel", event => { if (flickInput?.id === event.pointerId) cancelFlick(); });
            }
            key.addEventListener("lostpointercapture", event => { if (rows === keyboardRows && flickInput?.id === event.pointerId) cancelFlick(); releaseKeyPointer(event.pointerId); });
            key.addEventListener("pointerup", event => releaseKeyPointer(event.pointerId));
            key.addEventListener("pointercancel", event => releaseKeyPointer(event.pointerId));
            key.addEventListener("click", event => {
                if (!running || event.detail !== 0) return;
                screen.focus();
                if (phoneModifiers() && modifierCode(key)) toggleModifier(key);
                else keyTransitions.push(scan, -scan);
            });
            row.append(key);
            for (const alias of key.codes) keyboardKeys.set(alias, key);
        }
        block.append(row);
      }
      keyboard.append(block);
    }
    for (const code of ["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown"]) {
        const key = keyboardKeys.get(code);
        const placeholder = document.createComment(code);
        key.before(placeholder);
        dockCursorKeys.push({ key, placeholder });
    }
    function saveHighlightSetting(control, refresh) {
        try { control.checked = localStorage.getItem(control.id) !== "off"; } catch {}
        control.addEventListener("change", () => {
            try { localStorage.setItem(control.id, control.checked ? "on" : "off"); } catch {}
            refresh();
            if (running) screen.focus();
        });
    }
    saveHighlightSetting(highlightKeyboard, () => {
        for (const key of new Set(keyboardKeys.values())) showKeytop(key);
    });
    saveHighlightSetting(highlightGamepad, showPad);
    mobileHighlight.addEventListener("change", () => {
        for (const key of new Set(keyboardKeys.values())) showKeytop(key);
        showPad();
    });
    // Route left Alt through the same matrix as the on-screen GRAPH key.
    // Native SDL events can otherwise press and release within a single frame.
    function releaseGraph() {
        if (!graphDown) return;
        graphDown = false;
        physicalKeys.delete("AltLeft");
        showKeytop(keyboardKeys.get("AltLeft"));
        keyTransitions.push(-scancodes.AltLeft);
    }
    screen.addEventListener("blur", releaseGraph);
    for (const type of ["keydown", "keyup"]) {
        window.addEventListener(type, event => {
            if (!running || event.code !== "AltLeft" ||
                (event.target !== screen && !(graphDown && type === "keyup"))) return;
            event.preventDefault();
            event.stopImmediatePropagation();
            if (type === "keyup") return releaseGraph();
            if (graphDown || event.repeat) return;
            graphDown = true;
            physicalKeys.add("AltLeft");
            showKeytop(keyboardKeys.get("AltLeft"));
            keyTransitions.push(scancodes.AltLeft);
        }, true);
    }
    // JIS IMEs may translate Kana to a mode key or deliver only keyup.
    const kanaNames = new Set(["KanaMode", "Lang3", "Lang4", "Hiragana", "Katakana", "HiraganaKatakana"]);
    let kanaDown = false;
    let lastKanaDown = -Infinity;
    let kanaHighlightTimer;
    screen.addEventListener("blur", () => { kanaDown = false; });
    for (const type of ["keydown", "keyup"]) {
        window.addEventListener(type, event => {
            if (!running || event.target !== screen) return;
            const legacyKana = (!event.code || event.code === "Unidentified") &&
                [0x15, 0xf1, 0xf2].includes(event.keyCode);
            if (!kanaNames.has(event.code) && !kanaNames.has(event.key) && !legacyKana) return;
            event.preventDefault();
            event.stopImmediatePropagation();
            // Some JIS hosts report every press as repeat without a keyup.
            // Compare adjacent events so a continuous repeat burst stays suppressed.
            const down = type === "keydown";
            const send = down ? !kanaDown || !event.repeat || event.timeStamp - lastKanaDown >= 200 : !kanaDown;
            if (down) lastKanaDown = event.timeStamp;
            kanaDown = down;
            if (!send) return;
            keyTransitions.push(scancodes.KanaMode, -scancodes.KanaMode);
            const key = keyboardKeys.get("KanaMode");
            physicalKeys.add("KanaMode");
            showKeytop(key);
            clearTimeout(kanaHighlightTimer);
            kanaHighlightTimer = setTimeout(() => {
                physicalKeys.delete("KanaMode");
                showKeytop(key);
            }, 150);
        }, true);
    }
    // ALGO is a pulse in the guest, even when a JIS IME swallows keyup.
    // Keep its visual feedback a pulse too; other keys retain held highlighting.
    const algoCodes = new Set(["Backquote", "Lang5", "F13"]);
    let algoHighlightTimer;
    screen.addEventListener("keydown", event => {
        physicalKeys.add(event.code);
        const key = keyboardKeys.get(event.code);
        if (key) showKeytop(key);
        if (algoCodes.has(event.code)) {
            clearTimeout(algoHighlightTimer);
            algoHighlightTimer = setTimeout(() => {
                for (const code of algoCodes) physicalKeys.delete(code);
                showKeytop(keyboardKeys.get("Backquote"));
            }, 150);
        }
        refreshShiftLabels();
    });
    window.addEventListener("keyup", event => {
        physicalKeys.delete(event.code);
        const key = keyboardKeys.get(event.code);
        if (key) showKeytop(key);
        refreshShiftLabels();
    });
    screen.addEventListener("blur", () => {
        physicalKeys.clear();
        for (const key of keyboardKeys.values()) showKeytop(key);
        refreshShiftLabels();
    });
    window.addEventListener("blur", releaseAllInput);
    window.addEventListener("resize", () => { if (!phoneModifiers() && latchedModifiers.size) releaseAllInput(); });
    const hddRomRequired = document.querySelector("#hdd-rom-required");
    const media = [
        { id: "ipl", label: "IPL ROM", path: "/IPL.ROM", valid: size => size === 32768 },
        { id: "kanji", label: "漢字ROM", path: "/KANJI.ROM", valid: size => size === 262144 },
        { id: "boot-sasi", label: "SASI ROM", path: "/SASI.ROM", optional: true, valid: size => size === 32768 },
        { id: "dict", label: "辞書ROM", path: "/DICT.ROM", optional: true, valid: size => size === 262144 },
        { id: "disk", label: "FD1のD88", path: "/FD1.D88", slot: 1, optional: true, valid: size => size >= 0x2b0 },
        { id: "disk2", label: "FD2のD88", path: "/FD2.D88", slot: 2, optional: true, valid: size => size >= 0x2b0 },
        { id: "boot-tape", label: "CMT WAV / MZT", path: "/CMT.WAV", slot: 7, optional: true, valid: size => size >= 44 },
        { id: "boot-hdd", label: "HD1イメージ", path: "/HD1.HDD", slot: 5, optional: true,
          valid: size => size > 0 && size % 256 === 0 },
    ];
    let ready = false;
    let running = false;
    let hasSasi = false;
    let sequence = 0;
    let pending;
    const mounted = new Map();
    const saveExit = document.querySelector("#save-exit");
    const mediaSaveStatus = document.querySelector("#media-save-status");
    let recoveringMedia = false;
    let savingMedia = false;
    let mediaSaveError = "";
    function downloadFd(disk) {
        const link = document.createElement("a");
        link.href = URL.createObjectURL(new Blob([Module.FS.readFile(disk.path)], {type:"application/octet-stream"}));
        link.download = disk.name;
        link.click();
        setTimeout(() => URL.revokeObjectURL(link.href), 60000);
    }

    function confirmRemoval(target, disk) {
        const dialog = document.querySelector("#remove-fd");
        const warning = dialog.querySelector("#fd-warning");
        const save = dialog.querySelector("#save-fd");
        const saved = dialog.querySelector("#saved-fd");
        const discard = dialog.querySelector("#discard-fd");
        warning.textContent = "FD" + target + " の一時ディスク " + disk.name + " に変更があります。取り出しますか？";
        dialog.returnValue = "";
        saved.hidden = true;
        save.hidden = discard.hidden = false;
        save.onclick = () => {
            downloadFd(disk);
            warning.textContent = "D88のダウンロード完了を確認してください。保存できなかった場合はキャンセルしてください。";
            save.hidden = discard.hidden = true;
            saved.hidden = false;
        };
        return new Promise(resolve => {
            dialog.onclose = () => {
                save.onclick = dialog.onclose = null;
                resolve(["saved", "discard"].includes(dialog.returnValue));
            };
            dialog.showModal();
        });
    }

    const mediaStorage = window.createMediaStorage({
        confirmRemoval,
        readFile: path => Module.FS.readFile(path),
        changed({ saving, dirty }) {
            savingMedia = saving;
            mediaSaveStatus.textContent = saving ? "メディアを保存中です。完了するまでお待ちください。" :
                dirty.length ? "未保存 " + dirty.join("・") : "変更は保存済みです。";
            returnSetup.disabled = iplReset.disabled = saveExit.disabled = saving;
        },
    });
    function registerMounted(target, disk) {
        mounted.set(target, disk);
        mediaStorage.register(target, {
            ...disk,
            async saved(file, bytes) {
                disk.file = file;
                const item = media.find(item => item.slot === target);
                if (item) {
                    item.file = file;
                    item.bytes = bytes;
                    item.name = disk.name;
                    item.displayPath = disk.displayPath;
                    item.handle = disk.handle;
                    if (item === bootHdd) await saveSelection(item, {
                        file, handle: disk.handle, name: disk.name, displayPath: disk.displayPath,
                    });
                }
            },
        });
    }
    window.addEventListener("beforeunload", event => {
        if (mediaStorage.dirty() || savingMedia) {
            event.preventDefault();
            event.returnValue = "";
        }
    });


    const roms = media.filter(item => !item.slot);
    const bootHdd = media.find(item => item.slot === 5);
    const bootSasi = roms.find(item => item.id === "boot-sasi");
    const clearButtons = new Map(media.filter(item => item.slot || item === bootSasi)
        .map(item => [item, document.getElementById(`${item.id}-clear`)]));
    const romStore = new Promise((resolve, reject) => {
        const request = indexedDB.open("mz2500-web", 1);
        request.onupgradeneeded = () => request.result.createObjectStore("roms");
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
        request.onblocked = () => reject(new Error("ROMの保存先を開けませんでした"));
    });
    let storageUnavailable = false;
    const stateSlot = document.querySelector("#state-slot");
    const stateSave = document.querySelector("#state-save");
    const stateLoad = document.querySelector("#state-load");
    const stateStatus = document.querySelector("#state-status");
    const stateDates = Array(10).fill(null);
    let stateDb;
    let stateOperation;
    const statePath = slot => `/states/slot-${slot}.mzstate`;

    function updateStateButtons() {
        const locked = !running || paused || !stateDb || Boolean(stateOperation);
        stateSlot.disabled = locked;
        stateSave.disabled = locked;
        stateLoad.disabled = locked || !stateDates[Number(stateSlot.value)];
    }
    function showStateLabel(slot) {
        const date = stateDates[slot];
        stateSlot.options[slot].textContent = `#${slot}  ${date ? new Date(date).toLocaleString("ja-JP") : "\u7a7aき"}`;
    }
    for (let slot = 0; slot < stateDates.length; ++slot) {
        stateSlot.add(new Option("", String(slot)));
        showStateLabel(slot);
    }
    stateSlot.addEventListener("change", updateStateButtons);

    const stateStorage = new Promise((resolve, reject) => {
        const request = indexedDB.open("mz2500-states", 1);
        request.onupgradeneeded = () => request.result.createObjectStore("slots");
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
        request.onblocked = () => reject(new Error("State storage is blocked."));
    });
    function stateRecord(db, slot, record) {
        return new Promise((resolve, reject) => {
            const tx = db.transaction("slots", record ? "readwrite" : "readonly");
            const store = tx.objectStore("slots");
            const request = record ? store.put(record, slot) : store.get(slot);
            tx.oncomplete = () => resolve(request.result);
            tx.onabort = () => reject(tx.error);
        });
    }
    stateStorage.then(async db => {
        const dates = await Promise.all(stateDates.map((_, slot) => stateRecord(db, slot)));
        stateDb = db;
        for (const [slot, saved] of dates.entries()) {
            stateDates[slot] = saved?.date ?? null;
            showStateLabel(slot);
        }
        updateStateButtons();
    }).catch(() => {
        stateStatus.textContent = "\u30b9テートの保存先を開けません。";
    });

    function finishState(status) {
        const path = statePath(stateOperation.slot);
        if (Module.FS.analyzePath(path).exists) Module.FS.unlink(path);
        stateOperation = undefined;
        stateStatus.textContent = status;
        updateStateButtons();
    }
    async function requestState(saving) {
        if ((saving ? stateSave : stateLoad).disabled) return;
        const slot = Number(stateSlot.value);
        stateOperation = { slot, saving, queued: false, confirmed: false };
        updateStateButtons();
        try {
            if (!saving) {
                const record = await stateRecord(stateDb, slot);
                if (!record?.bytes) throw new Error("State slot is empty.");
                Module.FS.mkdirTree("/states");
                Module.FS.writeFile(statePath(slot), record.bytes);
            }
            if (!running) { finishState("Machine stopped."); return; }
            stateOperation.queued = true;
            stateStatus.textContent = paused ? "\u518d開すると処理します。" : "\u51e6理中\u2026";
        } catch (error) {
            finishState(error.message);
        }
    }
    stateSave.addEventListener("click", () => requestState(true));
    stateLoad.addEventListener("click", () => requestState(false));
    async function completeState(result, warnings) {
        if (!stateOperation) return;
        if (warnings) {
            if (window.confirm(warnings + "\n\u73fe在のメディアで復元を続けますか？")) {
                stateOperation.confirmed = stateOperation.queued = true;
                return;
            }
            finishState("\u5fa9元を取り消しました。");
            return;
        }
        try {
            const { slot, saving } = stateOperation;
            if (saving && result === "State saved.") {
                const bytes = Module.FS.readFile(statePath(slot));
                const date = Date.now();
                await stateRecord(stateDb, slot, { date, bytes });
                stateDates[slot] = date;
                showStateLabel(slot);
                result = "\u4fdd存しました。";
            } else if (result === "State loaded.") {
                result = "\u5fa9元しました。";
            }
            finishState(result);
        } catch (error) {
            finishState(error.message);
        }
    }


    async function saveSelection(item, selection) {
        try {
            const db = await romStore;
            await new Promise((resolve, reject) => {
                const transaction = db.transaction("roms", "readwrite");
                transaction.oncomplete = resolve;
                transaction.onabort = () => reject(transaction.error);
                const store = transaction.objectStore("roms");
                if (selection) store.put(selection, item.id);
                else store.delete(item.id);
            });
        } catch {
            storageUnavailable = true;
            if (running) status.textContent += ` 次回起動用に${item.label}を保存できませんでした。`;
            else updateStart();
        }
    }

    const slashBox = document.querySelector("#slash-boot");
    const slashInfo = document.querySelector("#slash-info");
    const slashCopy = document.querySelector("#slash-copy");
    const slashPaused = false;
    const canCopy = !slashPaused && typeof window.showDirectoryPicker === "function";
    if (!slashPaused && !canCopy) {
        const notice = document.createElement("div");
        notice.className = "boot-help";
        notice.textContent = "このブラウザでは読み取り専用です。読み書きにはPC版のChromeまたはEdgeをご利用ください。";
        slashBox.querySelector("summary").after(notice);
    }
    document.querySelector("#slash-copy-option").hidden = !canCopy;
    slashCopy.checked = canCopy;
    function copyHint() {
        slashInfo.textContent = slashCopy.checked ? "読み書き用のコピーを選択したフォルダ内に作成します。" : "読み取り専用でセットします。";
    }
    slashCopy.addEventListener("change", copyHint);
    copyHint();
    async function selectSlash(slots, images) {
        if (creatingDisk || running || recoveringMedia || media.some(m => m.loading)) return;
        if (slots.includes(5) && !bootSasi.bytes) {
            slashInfo.textContent = "HDD版にはSASI ROMを指定してください。";
            return;
        }
        const targets = media.filter(m => [1, 2, 5, 7].includes(m.slot));
        const selected = targets.filter(m => m.bytes).map(m => m.name);
        if (selected.length && !confirm("現在のFD・HD・CMTの選択を解除してセットしますか？\n" + selected.join("、"))) return;
        creatingDisk = true;
        const controls = [...document.querySelectorAll("#boot-files button:enabled, #boot-files input:enabled, #boot-mode:enabled")];
        controls.forEach(b => b.disabled = true);
        updateStart();
        try {
            const folder = slashCopy.checked ? await window.showDirectoryPicker({mode:"readwrite"}) : null;
            slashInfo.textContent = "slash起動セットを準備中です…";
            const disks = await window.prepareSlashBoot(slots, images, folder);
            for (const item of targets) {
                document.getElementById(item.id).value = "";
                const disk = disks.find(d => d.slot === item.slot);
                Object.assign(item, {restoreHandle:undefined, selectionChanged:true, selectedFile:disk?.file, error:undefined,
                    name:disk?.name, displayPath:disk?.displayPath ?? (disk ? "slash配布版 / " + disk.name : undefined), file:disk?.file, handle:disk?.handle, bytes:disk?.bytes});
            }
            setBootMode(0);
            const hd = disks.find(d => d.slot === 5);
            await saveSelection(bootHdd, hd?.handle ? {file:hd.file, handle:hd.handle, name:hd.name, displayPath:hd.displayPath} : undefined);
            slashInfo.textContent = folder ? "作業用コピーをセットしました。" : "配布版を読み取り専用でセットしました。";
        } catch (error) {
            if (error.name === "AbortError") copyHint();
            else slashInfo.textContent = "セットできませんでした。 " + error.message;
        } finally {
            creatingDisk = false;
            controls.forEach(b => b.disabled = false);
            updateStart();
        }
    }
    if (slashPaused) {
        slashBox.hidden = false;
        for (const id of ["slash-fd", "slash-hd"]) {
            const button = document.getElementById(id);
            button.disabled = true;
            button.hidden = false;
        }
        slashInfo.textContent = "配布イメージの確認中につき、一時停止しています。";
    } else fetch("slash-boot.json", {cache:"no-store"}).then(r => r.ok ? r.json() : {}).then(images => {
        for (const [id, slots] of [["slash-fd", [1,2]], ["slash-hd", [5]]]) {
            if (!slots.every(slot => images[slot])) continue;
            const button = document.getElementById(id);
            slashBox.hidden = button.hidden = false;
            button.addEventListener("click", () => selectSlash(slots, images));
        }
    }).catch(() => { /* Optional boot media are not installed. */ });

    let creatingDisk = false;
    function updateStart() {
        if (!running) {
            const ipl = media.find(item => item.id === "ipl");
            const revision = ipl.bytes && window.readIplRevision(ipl.bytes);
            compatBootSupported=Number(bootMode.value)===0&&supportsCompatBoot(revision);
            compatBootTarget.disabled=!compatBootSupported;

        }
        for (const item of media) {
            const indicator = document.getElementById(`${item.id}-state`);
            indicator.textContent = item.bytes ? "☑" : item.error ? "×" : item.loading ? "…" : "☐";
            indicator.title = item.bytes ? (item.displayPath || item.name) : item.error || (item.loading ? "読み込み中" : "未設定");
            indicator.setAttribute("aria-label", indicator.title);
            if (!item.slot || [1, 2, 5].includes(item.slot)) {
                const path = document.getElementById(item.id + "-path");
                if (path) {
                    path.hidden = !item.bytes;
                    const access = item.handle ? "読み書き" : item.restoreHandle ? "起動時に書き込み許可を確認" : "読み取り専用";
                    path.textContent = item.bytes ? (item === bootHdd ? "【" + access + "】" : "") + indicator.title : "";
                }
            }
        }
        const romSummary = document.querySelector("#rom-summary");
        const selectedRoms = media.filter(item => !item.slot && (!item.optional || item.bytes || item.loading || item.error));
        romSummary.textContent = selectedRoms.map(item => {
            const label = item.id === "ipl" ? "IPL" : item.id === "kanji" ? "KANJI" : item.label;
            return label + ": " + (item.loading ? "読み込み中" : item.error ? "エラー" : item.bytes ? item.name : "未設定");
        }).join(" / ");
        romSummary.title = romSummary.textContent;
        if (selectedRoms.some(item => item.error)) document.querySelector("#rom-settings").open = true;
        const mediaSummary = document.querySelector("#boot-media-summary");
        const bootMedia = media.filter(item => [1,2,5,7].includes(item.slot) && (item.bytes || item.loading || item.error));
        const labels = {1:"FD1",2:"FD2",5:"HD1",7:"CMT"};
        const mediaNames = bootMedia.map(item => labels[item.slot] + ": " + (item.loading ? "読み込み中" : item.error ? "エラー" : item.name));
        mediaSummary.textContent = mediaNames.length ? mediaNames.join(" / ") : "メディア未選択";
        mediaSummary.title = mediaSummary.textContent;
        if (bootMedia.some(item => item.error)) document.querySelector("#boot-media-settings").open = true;
        for (const [item, button] of clearButtons) {
            button.disabled = creatingDisk || (!item.bytes && !item.loading && !item.error);
        }
        const missing = media.filter(item => !item.optional && !item.bytes);
        const loading = media.some(item => item.loading);
        start.disabled = creatingDisk || !ready || running || recoveringMedia || loading || missing.length > 0;
        if (!ready || running || recoveringMedia) return;
        const messages = media.filter(item => item.loading || item.error || missing.includes(item))
            .map(item => `${item.label}：${item.error || (item.loading ? "読み込み中" : "未選択")}`);
        if (bootHdd.bytes && !bootSasi.bytes) {
            messages.push("SASI ROMが未設定のため、HD1はマウントせずに起動します。");
        }
        status.textContent = messages.join(" ／ ") || "準備完了。「起動」を押してください。";
        if (storageUnavailable) status.textContent += " 次回起動用のファイルを保存できませんでした。";
    }

    async function pickDisk(target = 5) {
        const [handle] = await window.showOpenFilePicker({
            types: [{ description: target <= 4 ? "D88 image" : "HDD image",
                accept: { "application/octet-stream": target <= 4 ? [".d88"] : [".hdd", ".img"] } }],
            multiple: false,
        });
        const mode = { mode: "readwrite" };
        const writable = await handle.requestPermission(mode).catch(() => "denied") === "granted";
        const file = await handle.getFile();
        if (target >= 5 && (!file.size || file.size % 256))
            throw new Error("256バイトセクタのHDDイメージを選んでください。");
        return { handle: writable ? handle : undefined, file };
    }

    const emmFolderButton = document.querySelector("#emm-folder");
    const emmFolderName = document.querySelector("#emm-folder-name");
    let emmFolder;
    const emmSwitch = document.querySelector("#emm-switch");
    const emmImport = document.querySelector("#emm-import");
    const emmExport = document.querySelector("#emm-export");
    const emmStatus = document.querySelector("#emm-status");
    let sharedEmm = window.emmFs.emptyDisk();
    let ordinaryEmm;
    let sharedMounted = false;
    let emmRequest;
    let emmBusy = false;
    function updateEmmPanel() {
        const enabled = running && activeBootMode === 0 && !paused && !emmBusy;
        emmFolderButton.disabled = !enabled || typeof window.showDirectoryPicker !== "function";
        emmSwitch.disabled = !enabled;
        emmSwitch.textContent = sharedMounted ? "通常EMMに戻す" : "共有用EMMに交換";
        emmImport.disabled = !enabled || !sharedMounted || !emmFolder;
        emmExport.disabled = !enabled || !sharedMounted || !emmFolder;
    }
    function requestEmm(action) {
        if (!running || paused || activeBootMode !== 0) throw new Error("MZ-2500モードで実行を再開してください。");
        return new Promise((resolve, reject) => { emmRequest = { action, resolve, reject }; });
    }
    async function emmAction(action) {
        if (emmBusy) return;
        emmBusy = true;
        updateEmmPanel();
        try { await action(); }
        catch (error) {
            if (error.name !== "AbortError") emmStatus.textContent = error.message || "EMMの操作に失敗しました。";
        } finally {
            emmBusy = false;
            updateEmmPanel();
        }
    }
    emmFolderButton.addEventListener("click", () => emmAction(async () => {
        emmFolder = await window.showDirectoryPicker({ mode: "readwrite" });
        emmFolderName.textContent = emmFolder.name;
        emmStatus.textContent = "";
    }));
    emmSwitch.addEventListener("click", () => emmAction(async () => {
        await requestEmm(bytes => {
            if (sharedMounted) {
                sharedEmm = bytes.slice();
                bytes.set(ordinaryEmm);
            } else {
                ordinaryEmm = bytes.slice();
                bytes.set(sharedEmm);
            }
            sharedMounted = !sharedMounted;
        });
        emmStatus.textContent = sharedMounted ? "共有用EMMを使用中（ステート保存対象外）" : "通常EMMを使用中";
    }));
    emmImport.addEventListener("click", () => emmAction(async () => {
        const files = [];
        let totalSize = 0;
        for await (const handle of emmFolder.values()) {
            if (handle.kind !== "file" || !/\.(obj|btx|bsd|brd)$/i.test(handle.name)) continue;
            const file = await handle.getFile();
            totalSize += file.size;
            if (totalSize > emmFs.capacity)
                throw new Error("総ファイルサイズが大きすぎます（上限 640 KiB）。");
            files.push(file);
        }
        if (!files.length) throw new Error("交換フォルダに取り込めるファイルがありません。");

        const contents = await Promise.all(files.map(async file => ({
            name: file.name,
            data: new Uint8Array(await file.arrayBuffer()),
        })));
        await requestEmm(bytes => {
            let updated = bytes;
            for (const { name, data } of contents)
                updated = emmFs.insert(updated, name, data);
            bytes.set(updated);
        });
        emmStatus.textContent = `${files.length}件をEMMに取り込みました。`;
    }));
    emmExport.addEventListener("click", () => emmAction(async () => {
        const outputs = await requestEmm(bytes => emmFs.entries(bytes)
            .filter(entry => entry.mode >= 1 && entry.mode <= 4)
            .map(entry => {
                const name = `${entry.name}.${emmFs.suffixes[entry.mode]}`;
                if (/[\\/:*?"<>|]/.test(name)) throw new Error(`交換フォルダに書き出せないファイル名です。 ${name}`);
                return { name, data: emmFs.extract(bytes, entry) };
            }));
        if (!outputs.length) throw new Error("共有用EMMに書き出せるファイルがありません。");

        const folder = emmFolder;
        let hasExisting = false;
        for (const output of outputs) {
            try {
                output.handle = await folder.getFileHandle(output.name);
                hasExisting = true;
            } catch (error) {
                if (error.name !== "NotFoundError") throw error;
            }
        }
        if (hasExisting && !window.confirm("ホスト側PCの交換フォルダをまとめて上書きします。よろしいですか？")) {
            emmStatus.textContent = "書き出しを中止しました。";
            return;
        }

        let written = 0;
        for (const output of outputs) {
            let writer;
            try {
                const handle = output.handle ?? await folder.getFileHandle(output.name, { create: true });
                writer = await handle.createWritable();
                await writer.write(output.data);
                await writer.close();
                written++;
            } catch (error) {
                if (writer) await writer.abort().catch(() => {});
                throw new Error(`${written}件を書き出しました。${output.name} で書き出しを中断しました。 ${error.message}`);
            }
        }
        emmStatus.textContent = `${written}件を交換フォルダに書き出しました。`;
    }));

    // Only the compatible slash IOCS requests text. Keep composition in the browser.
    const imeBar = document.getElementById("ime-bar");
    const imeToggle = document.getElementById("ime-toggle");
    const imeText = document.getElementById("ime-text");
    const imeError = document.getElementById("ime-error");
    const imeQueue = [];
    let composing = false, imeTimer, imeDiscard = false, imeUpdated = 0;
    function closeIme(discard = false) {
        clearTimeout(imeTimer);
        composing = false;
        imeText.hidden = true;
        imeText.value = imeError.textContent = "";
        imeToggle.setAttribute("aria-pressed", "false");
        if (discard) {
            imeQueue.length = 0;
            imeDiscard = true;
        }
    }
    function toggleIme() {
        if (!running || imeBar.hidden) return;
        if (!imeText.hidden) {
            closeIme();
            screen.focus({preventScroll:true});
            return;
        }
        releaseAllInput();
        imeToggle.setAttribute("aria-pressed", "true");
        imeText.hidden = false;
        imeText.focus();
    }
    function submitIme(control = 0) {
        clearTimeout(imeTimer);
        if (imeText.hidden || composing || (!imeText.value && !control)) return;
        try {
            const text = imeText.value.normalize("NFC");
            const bytes = window.webPico.encodeFilename(text);
            if (bytes.some(b => b < 32 || b === 127)) throw Error();
            if (control) bytes.push(control);
            if (imeQueue.length + bytes.length > 1024) {
                imeError.textContent = "入力が長すぎます。短く区切ってください。";
                return;
            }
            imeQueue.push(...bytes);
            imeUpdated = performance.now();
            imeText.value = imeError.textContent = "";
        } catch {
            imeError.textContent = "CP932に変換できない文字があります。";
        }
    }
    // Keep Safari from blurring the editor before the toggle click.
    imeToggle.addEventListener("pointerdown", event => {
        if (!imeText.hidden) event.preventDefault();
    });
    imeToggle.addEventListener("click", toggleIme);
    imeText.addEventListener("compositionstart", () => { composing = true; clearTimeout(imeTimer); });
    imeText.addEventListener("compositionend", () => {
        composing = false;
        clearTimeout(imeTimer);
        // Conversion confirmation only commits to the HTML input.
        // A subsequent Enter explicitly submits the confirmed text to the guest.
    });
    imeText.addEventListener("input", event => {
        imeError.textContent = "";
    });
    const imeNavigation = new Map([
        ["ArrowRight", 0x1c], ["ArrowLeft", 0x1d], ["ArrowUp", 0x1e],
        ["ArrowDown", 0x1f], ["Backspace", 0x08],
    ]);
    let imeHeldKey = "";
    for (const type of ["keydown","keyup","keypress"]) {
        window.addEventListener(type, event => {
            if (imeBar.hidden || !running) return;
            const field = event.target === imeText;
            if (!field && event.target !== screen) return;
            if (event.shiftKey && (event.code === "Convert" || event.key === "Convert" || event.keyCode === 28)) {
                event.preventDefault();
                event.stopImmediatePropagation();
                if (type === "keydown" && !event.repeat) toggleIme();
                return;
            }
            if (!field) return;
            event.stopImmediatePropagation();
            if (type === "keyup" && imeHeldKey === event.key) imeHeldKey = "";
            if (type !== "keydown" || composing || event.isComposing || event.keyCode === 229) return;
            if (imeNavigation.has(event.key)) {
                if (imeText.value || event.ctrlKey || event.altKey || event.metaKey || event.shiftKey) return;
                event.preventDefault();
                // Holding Backspace while editing must not continue into the guest.
                if (event.repeat && imeHeldKey !== event.key) return;
                imeHeldKey = event.key;
                submitIme(imeNavigation.get(event.key));
                return;
            }
            if (event.key === "Escape") { event.preventDefault(); toggleIme(); }
            if (event.key === "Enter") { event.preventDefault(); if (!event.repeat) submitIme(imeText.value ? 0 : 13); }
        }, true);
    }
    function suspendIme() {
        imeHeldKey = "";
        if (imeText.hidden) return;
        clearTimeout(imeTimer);
        composing = false;
        imeQueue.length = 0;
        imeDiscard = true;
    }
    imeText.addEventListener("blur", suspendIme);
    imeText.addEventListener("focus", releaseAllInput);
    window.addEventListener("blur", suspendIme);
    function slashIme(available, heap, offset, capacity) {
        if (!available || !running) {
            if (!imeBar.hidden) { closeIme(true); imeBar.hidden = true; }
            return 0;
        }
        if (imeBar.hidden) imeBar.hidden = false;
        if (imeDiscard) { imeDiscard = false; return -1; }
        if (!imeQueue.length) return 0;
        if (performance.now() - imeUpdated > 5000) { imeQueue.length = 0; return 0; }
        if (imeQueue.length > capacity) return 0;
        heap.set(imeQueue, offset);
        const count = imeQueue.length;
        imeQueue.length = 0;
        return count;
    }

    const feedDialog = document.querySelector("#feed-dialog");
    const feedText = document.querySelector("#feed-text");
    const feedFile = document.querySelector("#feed-file");
    const feedError = document.querySelector("#feed-error");
    const feedClear = document.querySelector("#feed-clear");
    const feedStart = document.querySelector("#feed-start");
    const feedOpen = document.querySelector("#feed-open");
    const feedStop = document.querySelector("#feed-stop");
    let feedBytes, stopFeed = false;
    feedOpen.onclick = () => {
        if (!running) return;
        feedDialog.showModal();
        feedText.focus();
    };
    feedDialog.onclose = () => screen.focus();
    for (const type of ["keydown","keyup","keypress"]) {
        window.addEventListener(type, event => {
            if (feedDialog.contains(event.target)) event.stopImmediatePropagation();
        }, true);
    }
    feedFile.onchange = async () => {
        const file = feedFile.files[0];
        if (!file) return;
        feedFile.disabled = feedClear.disabled = feedStart.disabled = true;
        feedError.textContent = "";
        try {
            if (file.size > 65536) throw Error("64KBを超えています。");
            const text = await file.text();
            if (/[^\x20-\x7e\t\r\n]/.test(text)) throw Error("半角英数字・記号のみ対応しています。");
            feedText.value = text;
        } catch (error) {
            feedError.textContent = error.message;
        } finally {
            feedFile.value = "";
            feedFile.disabled = feedClear.disabled = feedStart.disabled = false;
        }
    };
    feedClear.onclick = () => {
        feedText.value = "";
        feedError.textContent = "";
        feedText.focus();
    };
    document.querySelector("#feed-close").onclick = () => feedDialog.close();
    feedStart.onclick = () => {
        const text = feedText.value;
        if (!running || paused || !imeText.hidden || !text || text.length > 65536 || /[^\x20-\x7e\t\r\n]/.test(text)) {
            feedError.textContent = !running || paused ? "実行を再開してください。" :
                !imeText.hidden ? "日本語入力を解除してください。" : "半角のテキストを1～65536文字で入力してください。";
            return;
        }
        feedError.textContent = "";
        feedBytes = new TextEncoder().encode(text);
        feedOpen.hidden = true;
        feedStop.hidden = false;
        feedDialog.close();
    };
    feedStop.onclick = () => { stopFeed = true; screen.focus(); };

    let loadedIplRevision = "", loadedFontRevision = "";
    function showVersionInformation() {
        const ipl = media.find(item => item.id === "ipl"), kanji = media.find(item => item.id === "kanji");
        window.openRomVersionInformation({
            webVersion: document.querySelector(".web-version").firstChild.textContent.trim(),
            coreVersion: document.querySelector("#core-version").textContent.replace(/^\s*\/\s*/, "").trim(),
            iplName: ipl.name || "未設定", kanjiName: kanji.name || "未設定",
            iplRevision: running ? loadedIplRevision : ipl.bytes && readIplRevision(ipl.bytes),
            fontRevision: running ? loadedFontRevision : undefined,
            fontBytes: kanji.bytes,
        });
    }
    document.querySelector("#version-info-open").addEventListener("click", showVersionInformation);
    window.Module = {
        versionInformation: showVersionInformation,
        fontRevision(revision) { loadedFontRevision = revision; },
        compatBootTarget:()=>Number(compatBootTarget.value),
        setCompatBootTarget(value){compatBootTarget.value=String(value);saveCompatBootTarget();},
        compatBootAvailable(available){compatBootSupported=available;compatBootTarget.disabled=!available;iplReset.title=available?"右クリック・長押し: 今回だけの起動先":"IPLリセット";},
        bootHeldKeys:()=> (bootHeld.has("KeyH")?1:0)|(bootHeld.has("Space")?2:0)|(bootHeld.has("KeyF")?4:0),
        takeCompatBootRequest(){const request=compatBootRequest;compatBootRequest=0;return request;},
        compatBootResult(message){status.textContent=message;},
        crtMode() { return Number(crtMode.value) | (virtual16.checked ? 2 : 0); },
        setCrtMode(value) { virtual16.checked = !!(value & 2); saveVirtual16(); crtMode.value = value & 1 ? "1" : "0"; saveCrtMode(); },
        iplRevision(revision) { loadedIplRevision = revision; },
        feedRequest() {
            if (stopFeed) { stopFeed = false; feedBytes = undefined; return -1; }
            return feedBytes?.length || 0;
        },
        feedRead(heap, pointer) { heap.set(feedBytes, pointer); feedBytes = undefined; },
        feedSlow: () => document.querySelector("#feed-slow").checked,
        feedError(message) { status.textContent = message; },
        feedProgress(position, total) {
            feedOpen.hidden = !!total;
            feedStop.hidden = !total;
            if (total) feedStop.textContent = "入力中止 " + position + "/" + total;
            else { stopFeed = false; feedBytes = undefined; }
        },
        slashIme,
        pico: window.webPico,
        syncEmm(bytes, phase) {
            // Park the ordinary 640 KB only while the exchange disk is mounted.
            // The core retains ordinary RAM across IPL and formats it on a resize.
            if (phase === 1 && sharedMounted) {
                ordinaryEmm = bytes.slice();
                bytes.set(sharedEmm);
            }
            if (phase === 2 && sharedMounted) {
                sharedEmm = bytes.slice();
                bytes.set(ordinaryEmm);
            }
            if (phase === 0 && emmRequest) {
                const { action, resolve, reject } = emmRequest;
                emmRequest = undefined;
                try { resolve(action(bytes)); }
                catch (error) { reject(error); }
            }
            return sharedMounted;
        },
        fdAction(target) { return pending?.slot === target ? pending.action || 0 : 0; },
        fdProtection(target, fallback) {
            const disk = pending?.installing && pending.slot === target ? pending : mounted.get(target);
            return disk?.temporary ? Boolean(disk.protected) : fallback;
        },
        fdSetProtection(target, value) {
            const disk = mounted.get(target);
            if (!disk?.temporary) return false;
            disk.protected = Boolean(value);
            return true;
        },
        mediaWritable(target) {
            if (pending?.installing && pending.slot === target) return Boolean(pending.handle || pending.temporary);
            return mediaStorage.writable(target);
        },
        hddWritable(unit) { return Module.mediaWritable(unit + 5); },
        markMediaDirty(target) { return mediaStorage.markDirty(target); },
        async flushMedia(target = 0, removing = false) {
            mediaSaveError = "";
            try {
                await mediaStorage.flush(target, removing);
                return true;
            } catch (error) {
                mediaSaveError = error.message + " メモリ上の変更は保持しています。再試行してください。";
                status.textContent = mediaSaveError;
                return false;
            }
        },
        serial: window.webSerial,
        bootMode: () => Number(bootMode.value),
        profileEnabled: new URLSearchParams(location.search).has("profile"),
        executionProfile(core, render, wait) {
            let output = document.querySelector("#execution-profile");
            if (!output) {
                output = document.createElement("output"); output.id = "execution-profile";
                output.style.cssText = "display:block;font-size:.75rem;margin-top:6px;overflow-wrap:anywhere";
                document.querySelector(".debug-controls").after(output);
            }
            output.textContent = `1フレーム: 実行 ${core.toFixed(1)}ms / 描画 ${render.toFixed(1)}ms / 待機 ${wait.toFixed(1)}ms`;
        },
        initialCpuClock() { timingRequest = 0; return Number(cpuClock.value); },
        initialExecutionSpeed: () => Number(executionSpeed.value),
        takeTimingRequest() { const request = timingRequest; timingRequest = 0; return request; },
        frameSkip() { return divisor; },
        executionRate(clock, speed, measured, fps) {
            if (!timingRequest) {
                cpuClock.value = String(clock);
                executionSpeed.value = String(speed);
            }
            executionRate.textContent = paused ? "一時停止" : measured < 0 ? "計測中"
                : (speed ? `達成率 ${Math.round(measured * 10000 / speed)}%` : `実測 ×${measured.toFixed(2)}`) + (fps >= 0 ? ` / ${fps.toFixed(1)} FPS` : "");
        },
        setBootMode,
        showMachineMode,
        takeDebugCommand() {
            const command = debugCommand;
            debugCommand = 0;
            return command;
        },
        debugVideoRequest(index) {
            const item = debugScreens[index];
            if (selectedTab < 2 || item.panel.hidden || performance.now() < item.next) return 0;
            item.next = performance.now() + 100;
            return selectedMemoryView === 1 ? Number(pcgMode.value) : selectedMemoryView + 8 * Number(item.page.value);
        },
        debugVideoPages(index, count) {
            const item = debugScreens[index];
            const multiplePages = count > 1;
            if (selectedMemoryView !== 1 && index === 0) {
                const comparison = debugScreens[1];
                if (comparison.panel.hidden && multiplePages) comparison.next = 0;
                comparison.panel.hidden = !multiplePages;
            }
            item.pageLabel.hidden = !multiplePages;
            if (item.count === count) return;
            const selected = Number(item.page.value);
            item.count = count;
            item.page.options.length = 0;
            for (let i = 0; i < count; i++) item.page.add(new Option(`Page ${i}`, String(i + 1)));
            item.page.value = String(selected >= 1 && selected <= count ? selected : Math.min(index + 1, count));
        },
        takeDebuggerLine() {
            const command = debuggerLine;
            debuggerLine = "";
            return command;
        },
        debuggerOutput: appendDebuggerOutput,
        debugRegistersVisible() { return selectedTab === 1; },
        debugRegisters(text) {
            if (debugRegisters.textContent !== text) debugRegisters.textContent = text;
        },
        debugVideo: drawDebugVideo,
        debugPaused(isPaused, pc) { setExecutionState(isPaused ? "paused" : "running", pc); },
        monitorMode() {
            try {
                const mode = localStorage.getItem("monitor-mode");
                if (mode !== null) return Number(mode);
                const legacy = localStorage.getItem("green-monitor");
                return legacy === null ? -1 : Number(legacy !== "off");
            } catch { return -1; }
        },
        setMonitorMode(mode) {
            try { localStorage.setItem("monitor-mode", String(mode)); } catch {}
        },
        prepareEmmReset(bytes, kib, sharedActive) {
            if (!running || emmBusy || emmRequest || pending || stateOperation) return -1;
            const size = kib === 1024 ? "1 MB" : "640 KB";
            const message = "通常EMM（" + size + "）を初期化してIPL再起動しますか？通常EMMの全データが消去されます。" +
                (sharedMounted ? "共有用EMMの内容は保持し、通常EMMに切り替えて再起動します。交換フォルダのファイルは変更しません。" : "");
            if (!window.confirm(message)) return 0;
            // In compatibility modes the shared disk may be selected but not mapped.
            if (sharedMounted && sharedActive) sharedEmm = bytes.slice();
            sharedMounted = false;
            ordinaryEmm = undefined;
            emmStatus.textContent = "通常EMMを初期化してIPL再起動します。共有用EMMは保持されます。";
            updateEmmPanel();
            return 1;
        },
        confirmEmmChange(enabled) {
            const size = enabled ? "1 MB" : "640 KB";
            return window.confirm("EMMを" + size + "に変更しますか？次のIPLリセットで通常EMMの全データが消えます。共有用EMMは保持されます。");
        },
        emmExpansion() { return emmExpansion.checked ? 1 : 0; },
        setEmmExpansion(enabled) { emmExpansion.checked = Boolean(enabled); emmExpansion.dispatchEvent(new Event("change")); },
        mountedMediaName(target) { return mounted.get(target)?.name ?? ""; },
        menuResetPending() { return pending?.slot >= 8; },
        mediaEjected(target) {
            const current = mounted.get(target);
            if (current) Module.FS.unlink(current.path);
            mediaStorage.remove(target);
            mounted.delete(target);
            updateMount();
        },
        chooseMedia(target) {
            if (pending || savingMedia) return;
            slot.value = String(target);
            updateMount();
            if (chooseMedia.disabled) {
                status.textContent = "\u8d77\u52d5\u8a2d\u5b9a\u3067 SASI ROM \u3092\u6307\u5b9a\u3057\u3066\u304f\u3060\u3055\u3044\u3002";
                return;
            }
            if (target <= 6 && window.showOpenFilePicker) {
                selectRunningDisk(target);
                return;
            }
            try {
                if (mediaFile.showPicker) mediaFile.showPicker();
                else mediaFile.click();
            } catch {
                chooseMedia.focus();
                status.textContent = "\u300c\u65b0\u3057\u3044\u30a4\u30e1\u30fc\u30b8\u3092\u9078\u3076\u300d\u3092\u62bc\u3057\u3066\u304f\u3060\u3055\u3044\u3002";
            }
        },
        locateFile: (path, prefix) => prefix + path + (path.endsWith(".wasm") ? "?v=web-media-save-1" : ""),
        shareDrive(kind) {
            const name = ["", "HOST:", "HOS:"][kind];
            document.querySelector("#share-heading").textContent = name ? "共有フォルダ（" + name + "）" : "共有フォルダ";
            window.webPico.setShareDrive(name);
        },
        machineStopped() {
            Module.shareDrive(0);
            Module.feedProgress(0, 0);
            if (feedDialog.open) feedDialog.close();
            slashIme(0);
            void window.webSerial.disconnect();
            showMachineMode(0);
            if (!running && !recoveringMedia) return;
            if (mediaStorage.dirty()) {
                recoveringMedia = true;
                running = false;
                pending = undefined;
                setExecutionState("idle", 0);
                start.disabled = true;
                saveExit.disabled = false;
                status.textContent = "未保存のメディアを保持しています。「終了して保存」で保存を再試行してください。";
                return;
            }
            recoveringMedia = false;
            for (const [target] of mounted) mediaStorage.remove(target);
            for (const path of [...media.map(item => item.path), ...Array.from(mounted.values(), item => item.path)]) {
                if (Module.FS.analyzePath(path).exists) Module.FS.unlink(path);
            }
            mounted.clear();
            pending = undefined;
            hasSasi = false;
            guestPads = guestJoyReads = 0;
            clearPad();
            keyTransitions.length = 0; kanaHoldFrames = graphHoldFrames = 0;
            graphDown = false;
            sampledKeys.clear();
            running = false;
            if (emmRequest) {
                emmRequest.reject(new Error("エミュレータが停止しました。"));
                emmRequest = undefined;
            }
            sharedMounted = false;
            ordinaryEmm = undefined;
            emmStatus.textContent = "";
            if (stateOperation?.queued) finishState("Machine stopped.");
            debugCommand = 0;
            setExecutionState("idle", 0);
            debugRegisters.textContent = "起動するとレジスタとMMUが表示されます。";
            for (const item of debugScreens) item.canvas.clearRect(0, 0, 640, 400);
            mount.disabled = false;
            mount.hidden = joyReadStatus.hidden = true;
            window.webPico.lockSetup(false);
            document.querySelector("#boot-files").hidden = false;
            updateStart();
            start.focus();
        },
        setTapeAudio(mode, compatibilityData) {
            tapeAudio.value = String(mode);
            tapeDataAudio.checked = Boolean(compatibilityData);
            saveTapeAudio();
        },
        audioLevels(compatibility) {
            showTapeAudio(compatibility);
            return (muted ? 0 : masterVolume.valueAsNumber) | (cassetteVolume.valueAsNumber << 8) |
                (Number(tapeAudio.value) << 16) | (Number(tapeDataAudio.checked) << 18);
        },
        stateNext() {
            if (!stateOperation?.queued) return 0;
            stateOperation.queued = false;
            return (stateOperation.slot + 1) | (stateOperation.saving ? 16 : 0) | (stateOperation.confirmed ? 32 : 0);
        },
        stateComplete(result, warnings) {
            setTimeout(() => completeState(result, warnings), 0);
        },
        locateFile(path,prefix){
            const hash=document.querySelector('meta[name="mz2500-wasm-sha256"]')?.content;
            return prefix+path+(hash&&path.endsWith('.wasm')?'?v='+hash:'');
        },
        canvas: screen,
        mouseCaptured,
        mouseInputGeneration(){return mouseInputGeneration;},
        setMouseCapture,
        mouseCoordinatePreference(){try{return localStorage.getItem('mouse-coordinates')||'iocs';}catch{return 'iocs';}},
        mouseCoordinates(value){if(value.mode!==mouseInfo.mode){try{localStorage.setItem('mouse-coordinates',value.mode);}catch{}}mouseInfo=value;},
        getMouseCoordinates(){return {...mouseInfo};},
        mouseTarget(axis){return mouseTarget[axis];},
        mouseTargetComplete(){if(!screenPointer)mouseTarget=[-1,-1];},
        takeMouseAxis(axis) {const delta=Math.trunc(mouseDelta[axis]);mouseDelta[axis]-=delta;return delta;},
        mouseButtons() {
            if(!mouseCaptured())return 0;
            let bits=mouseButtonBits;
            if(mouseTapPending){bits|=4;mouseTapPending=false;}
            return bits;
        },
        noInitialRun: true,
        onRuntimeInitialized() {
            if (typeof Module._mz2500_core_version === "function") {
                const coreVersion = document.querySelector("#core-version");
                coreVersion.textContent = ` / Core v${Module.UTF8ToString(Module._mz2500_core_version())}`;
                coreVersion.hidden = false;
            }
            ready = true;
            updateStart();
        },
        onAbort(reason) {
            status.textContent = `実行エラー ${reason}`;
        },
        joystickState(buttons) {
            guestPads = buttons;
            showPad();
        },
        joystickReads(status) {
            guestJoyReads = status;
            showJoyReads();
        },
        joystickTrace: joyTrace.hidden ? undefined : line => {
            joyTraceLines.push(line);
            if (joyTraceLines.length > 128) joyTraceLines.shift();
            joyTrace.value = joyTraceLines.join("\n");
            joyTrace.scrollTop = joyTrace.scrollHeight;
        },
        joystickInput() {
            let buttons = padTaps;
            for (const mask of heldPadKeys.values()) buttons |= mask;
            // Keep short trigger clicks visible across guest polling intervals.
            for (const [mask, remaining] of triggerFrames) {
                buttons |= mask;
                if (remaining === 1) triggerFrames.delete(mask);
                else triggerFrames.set(mask, remaining - 1);
            }
            padTaps = 0;
            showPad();
            return buttons << (Number(joyPort.value) * 6);
        },
        keyboardInput() {
            const next = keyTransitions[0];
            if (next === 0) keyTransitions.shift();
            // A fast tap must remain down for at least one emulator frame.
            if (!next || sampledKeys.has(Math.abs(next)) ||
                (graphHoldFrames && Math.abs(next) === scancodes.AltLeft) ||
                (kanaHoldFrames && Math.abs(next) === scancodes.KanaMode)) {
                if (graphHoldFrames) --graphHoldFrames;
                if (kanaHoldFrames) --kanaHoldFrames;
                sampledKeys.clear();
                return 0;
            }
            sampledKeys.add(Math.abs(next));
            const transition = keyTransitions.shift();
            if (transition === scancodes.AltLeft) graphHoldFrames = 3;
            if (Math.abs(transition) === scancodes.KanaMode) kanaHoldFrames = 4;
            if (transition > 0) guestWebKeys.add(transition); else guestWebKeys.delete(-transition);
            return transition;
        },
        mediaNext(pointer, capacity) {
            if (!pending) return 0;
            if (pending.slot >= 8) return pending.slot;
            pending.installing = !!pending.path;
            mediaSaveError = "";
            Module.stringToUTF8(pending.path, pointer, capacity);
            return pending.slot;
        },
        mediaComplete(ok, message) {
            const request = pending;
            pending = undefined;
            if (request.action < 0) {
                mount.disabled = false;
                if (ok && request.action === -2) {
                    downloadFd(mounted.get(request.slot));
                    status.textContent = "D88のダウンロードを開始しました。一時ディスクは取り出し時にも保存を確認します。";
                } else status.textContent = mediaSaveError || Module.UTF8ToString(message);
                return;
            }
            if (request.slot >= 8) {
                if (ok) status.textContent = request.slot === 8 ?
                    "IPLリセットを実行しました。" : Module.UTF8ToString(message);
                mount.disabled = false;
                return;
            }
            if (ok) {
                const previous = mounted.get(request.slot);
                if (previous) Module.FS.unlink(previous.path);
                registerMounted(request.slot, { temporary:request.temporary, path: request.path, name: request.name, handle: request.handle, file: request.file });
                if (request.slot === 5) {
                    bootHdd.bytes = request.bytes;
                    bootHdd.restoreHandle = undefined;
                    bootHdd.handle = request.handle;
                    bootHdd.file = request.file;
                    bootHdd.name = request.name;
                    bootHdd.displayPath = undefined;
                    bootHdd.error = undefined;
                    saveSelection(bootHdd, { file: request.file, handle: request.handle, name: request.name });
                }
                updateMount();
            } else {
                if (Module.FS.analyzePath(request.path).exists) Module.FS.unlink(request.path);
            }
            status.textContent = !ok && mediaSaveError ? mediaSaveError :
                `${request.name} — ${Module.UTF8ToString(message)}`;
            mount.disabled = false;
        },
    };

    for (const item of media) {
        const input = document.getElementById(item.id);
        document.getElementById(`${item.id}-choose`).addEventListener("click", async () => {
            if (!item.slot || item.slot === 7 || !window.showOpenFilePicker) { input.click(); return; }
            try {
                const { handle, file } = await pickDisk(item.slot);
                await readSelection(file, handle);
            } catch (error) {
                if (error.name !== "AbortError") status.textContent = error.message;
            }
        });
        const readSelection = async (file = input.files[0], handle) => {
            if (file && item.selectedFile === file) return;
            if (item.slot) copyHint();
            item.restoreHandle = undefined;
            item.selectedFile = file;
            item.displayPath = undefined;
            item.handle = undefined;
            item.selectionChanged = true;
            item.bytes = undefined;
            item.error = undefined;
            item.loading = Boolean(file);
            updateStart();
            if (!file) return;
            try {
                if (!item.valid(file.size)) throw new Error("このファイルは使用できません");
                const bytes = new Uint8Array(await file.arrayBuffer());
                if (item.selectedFile !== file) return;
                item.bytes = bytes;
                item.name = file.name;
                if (item.slot && item.slot <= 6) {
                    item.file = file;
                    item.handle = handle;
                }
                if (!item.slot) saveSelection(item, { bytes, name: file.name });
                if (item === bootHdd) {
                    item.handle = handle;
                    item.file = file;
                    saveSelection(item, { file, handle, name: file.name });
                }
            } catch (error) {
                if (item.selectedFile !== file) return;
                item.error = error.message;
            }
            item.loading = false;
            updateStart();
        };
        input.addEventListener("change", () => readSelection());
        window.addEventListener("pageshow", () => {
            if (input.files.length) readSelection();
        });
        if (input.files.length) readSelection();
    }

    for (const [item, button] of clearButtons) {
        button.addEventListener("click", () => {
            if (item.slot) copyHint();
            document.getElementById(item.id).value = "";
            item.selectionChanged = true;
            item.restoreHandle = item.selectedFile = item.displayPath = item.bytes = item.name = item.error = item.handle = item.file = undefined;
            item.loading = false;
            if (item === bootHdd || item === bootSasi) saveSelection(item);
            updateStart();
        });
    }

    // Optional distribution manifest. User selections always take priority.
    const bundledRoms = fetch("compatible-roms.json", {cache:"no-store"}).then(async r => {
        if (!r.ok) throw new Error("互換ROMの設定を読み込めません");
        const m = await r.json();
        if (m.version !== 1 || !m.roms || typeof m.roms !== "object") throw new Error("互換ROMの設定が不正です");
        return m.roms;
    });
    bundledRoms.catch(() => {});
    const compatibleHelp = document.createElement("p");
    compatibleHelp.id = "compatible-rom-help";
    compatibleHelp.className = "boot-help";
    compatibleHelp.hidden = true;
    compatibleHelp.textContent = "未指定時は内蔵互換ROMを使用します。「参照」で別のROMを選べます。";
    document.querySelector("#rom-privacy").before(compatibleHelp);
    bundledRoms.then(entries => { compatibleHelp.hidden = !entries.ipl && !entries.kanji; }).catch(() => {});

    async function useBundledRom(item) {
        if (!["ipl","kanji"].includes(item.id) || item.selectionChanged || running) return;
        item.loading = true;
        updateStart();
        try {
            const entries = await bundledRoms;
            const entry = entries[item.id];
            if (!entry) return;
            const url = new URL(entry.url, location.href);
            if (!["http:","https:"].includes(url.protocol) || !entry.name)
                throw new Error("互換ROMの設定が不正です");
            const response = await fetch(url, {cache:"no-store"});
            if (!response.ok) throw new Error("互換ROMを読み込めません");
            const bytes = new Uint8Array(await response.arrayBuffer());
            if (!item.valid(bytes.length)) throw new Error("互換ROMのサイズが不正です");
            if (item.selectionChanged || running) return;
            item.bytes = bytes;
            item.name = entry.name;
        } catch (error) {
            if (!item.selectionChanged && !running) item.error = error.message;
        } finally {
            if (!item.selectionChanged && !running) {item.loading = false;updateStart();}
        }
    }
    for (const item of roms.filter(r=>["ipl","kanji"].includes(r.id))) {
        const button = document.createElement("button");
        button.type = "button";button.id = item.id + "-bundled";button.textContent = "内蔵互換ROM";
        button.hidden = true;
        const choose=document.getElementById(item.id+"-choose");
        const actions=document.createElement("span");actions.className="rom-actions";choose.before(actions);
        actions.append(button," ",choose);
        bundledRoms.then(entries=>{button.hidden=!entries[item.id];}).catch(()=>{});
        button.addEventListener("click",async()=>{
            if (running) return;
            document.getElementById(item.id).value="";
            item.selectionChanged=false;item.selectedFile=undefined;
            item.bytes=item.name=item.error=undefined;
            await saveSelection(item);
            await useBundledRom(item);
        });
    }
    romStore.then(db => {
        const store = db.transaction("roms", "readonly").objectStore("roms");
        for (const item of [...roms, bootHdd]) {
            const request = store.get(item.id);
            request.onsuccess = async () => {
                const saved = request.result;
                if (item.selectionChanged || running || recoveringMedia || (creatingDisk && item === bootHdd)) return;
                if (!saved) { await useBundledRom(item); return; }
                item.loading = true;
                updateStart();
                try {
                    const file = saved.handle ? await saved.handle.getFile() : saved.file;
                    const bytes = file ? new Uint8Array(await file.arrayBuffer()) : saved.bytes;
                    const writable = saved.handle && await saved.handle.queryPermission({ mode: "readwrite" }) === "granted";
                    if (item.selectionChanged || running) return;
                    if (!item.valid(bytes?.length)) throw new Error("保存したファイルを使用できません");
                    item.bytes = bytes;
                    item.name = saved.name;
                    item.displayPath = saved.displayPath;
                    item.file = file;
                    item.handle = writable ? saved.handle : undefined;
                    if (item === bootHdd && !writable) item.restoreHandle = saved.handle;
                } catch {
                    if (item.selectionChanged || running) return;
                    item.error = "保存したファイルを読み込めません";
                }
                item.loading = false;
                updateStart();
            };
        }
    }).catch(() => {
        storageUnavailable = true;
        for (const item of roms) useBundledRom(item);
        updateStart();
    });
    updateStart();

    setup.addEventListener("submit", async event => {
        event.preventDefault();
        if (start.disabled || !window.webPico.ready()) return;
        if (bootSasi.bytes && bootHdd.bytes && !bootHdd.handle) {
            const handle = bootHdd.restoreHandle;
            if (handle) {
                bootHdd.loading = true;
                updateStart();
                const granted = await handle.requestPermission({mode:"readwrite"}).catch(() => "denied");
                if (bootHdd.restoreHandle !== handle) return;
                bootHdd.loading = false;
                if (granted === "granted") {
                    bootHdd.handle = handle;
                    bootHdd.restoreHandle = undefined;
                }
                updateStart();
                if (start.disabled || !window.webPico.ready()) return;
            }
            if (!bootHdd.handle && !confirm("HD1「" + (bootHdd.displayPath || bootHdd.name) +
                "」は読み取り専用です。変更は保存できません。\nこのまま起動しますか？")) return;
        }
        window.webPico.lockSetup(true);
        running = true;
        debugCommand = 0;
        const startupFailed = error => {
            console.error(error);
            Module.machineStopped();
            status.textContent = `起動に失敗しました。 ${error?.message ?? error}`;
        };
        try {
            setExecutionState("running", 0);
            updateStart();
            document.querySelector("#boot-files").hidden = true;
            for (const item of media) {
                if (!item.bytes || (item === bootHdd && !bootSasi.bytes)) continue;
                if (item.slot === 7) item.path = /\.mzt$/i.test(item.name) ? "/CMT.MZT" : "/CMT.WAV";
                Module.FS.writeFile(item.path, item.bytes, { canOwn: true });
                if (item.id === "boot-sasi") hasSasi = true;
                if (item.slot) registerMounted(item.slot, { path: item.path, name: item.name, displayPath: item.displayPath, handle: item.handle, file: item.file });
            }
            mount.hidden = false;
            joyReadStatus.hidden = false;
            showJoyReads();
            updateMount();
            status.textContent = "実行中。画面をクリックするとキー入力できます。";
            screen.focus();
            const args = ["/IPL.ROM", mounted.get(1)?.path ?? "", "/KANJI.ROM"];
            if (mounted.has(5)) args.push("--hdd", mounted.get(5).path, "/SASI.ROM");
            if (mounted.has(2)) args.push("--fd2", mounted.get(2).path);
            const startup = Module.callMain(args);
            if (startup?.catch) startup.catch(startupFailed);
        } catch (error) {
            startupFailed(error);
        }
    });
    function updateMount() {
        const target = Number(slot.value);
        const hardDisk = target === 5 || target === 6;
        document.querySelector("#fd-tools").hidden = target < 1 || target > 4;
        document.querySelector("#download-fd").hidden = document.querySelector("#eject-fd").hidden =
            !mounted.get(target)?.temporary;
        for (const row of mountedMedia) {
            const drive = Number(row.dataset.mountedSlot);
            const current = mounted.get(drive);
            const access = current && (drive === 5 || drive === 6) ? (current.handle ? "（読み書き）" : "（読み取り専用）") : "";
            const missingSasi = drive === 5 && bootHdd.bytes && !hasSasi;
            row.textContent = current ? (current.displayPath || current.name) + (current.temporary ? "（一時）" : "") + access
                : missingSasi ? `${bootHdd.displayPath || bootHdd.name}（未装着・SASI ROM未設定）` : "未装着";
            row.toggleAttribute("data-empty", !current);
            row.previousElementSibling.setAttribute("aria-current", String(drive === target));
        }
        hddRomRequired.hidden = !hardDisk || hasSasi;
        chooseMedia.disabled = hardDisk && !hasSasi;
        mediaFile.accept = target === 7 ? ".wav,.mzt" : hardDisk ? ".hdd,.img" : ".d88";
    }

    function requestFd(target, action) {
        if (!running || pending || savingMedia || mount.disabled || target < 1 || target > 4) return;
        if (action < 0 && !mounted.get(target)?.temporary) return;
        pending = { slot:target, action, temporary:action > 0,
            name:"FD" + target + (action === 2 ? "-2DD.d88" : "-2D.d88"),
            path:action > 0 ? "/temporary-" + (++sequence) + ".d88" : "" };
        mount.disabled = true;
        if (paused) debugCommand = 2;
        screen.focus();
    }
    document.querySelector("#new-fd").onclick = () => {
        const target = Number(slot.value);
        const dialog = document.querySelector("#create-fd");
        dialog.querySelector("#create-title").textContent = "FD" + target + " に一時ディスクを作成";
        dialog.returnValue = "";
        dialog.onclose = () => {
            if (dialog.returnValue === "create") requestFd(target, Number(dialog.querySelector("#fd-type").value));
        };
        dialog.showModal();
    };
    document.querySelector("#download-fd").onclick = () => requestFd(Number(slot.value), -2);
    document.querySelector("#eject-fd").onclick = () => requestFd(Number(slot.value), -1);
    slot.addEventListener("change", updateMount);
    chooseMedia.addEventListener("click", () => Module.chooseMedia(Number(slot.value)));
    const copyScreenshot = document.querySelector("#copy-screenshot");
    copyScreenshot.disabled = typeof ClipboardItem !== "function" || !navigator.clipboard?.write;
    copyScreenshot.addEventListener("click", async () => {
        if (!running) return;
        try {
            // Ask for clipboard access during the click. PNG encoding can finish asynchronously.
            const png = new Promise((resolve, reject) => screen.toBlob(blob => {
                if (blob) resolve(blob);
                else reject(new Error("PNG encoding failed"));
            }, "image/png"));
            await navigator.clipboard.write([new ClipboardItem({ "image/png": png })]);
            status.textContent = "画像をクリップボードにコピーしました。";
        } catch {
            status.textContent = "画像をコピーできませんでした。PNG保存は利用できます。";
        }
    });
    document.querySelector("#save-screenshot").addEventListener("click", () => {
        if (!running) return;
        const timestamp = new Date().toISOString().replace(/[:.]/g, "-");
        screen.toBlob(blob => {
            if (!blob) {
                status.textContent = "スクリーンショットを保存できませんでした。";
                return;
            }
            const url = URL.createObjectURL(blob);
            const link = document.createElement("a");
            link.href = url;
            link.download = `MZ-2500-${timestamp}.png`;
            document.body.append(link);
            link.click();
            link.remove();
            setTimeout(() => URL.revokeObjectURL(url), 60000);
        }, "image/png");
    });
    iplReset.addEventListener("click", () => {
        if (pending || savingMedia) return;
        pending = { slot: 8 };
        if (paused) debugCommand = 2;
        mount.disabled = true;
        screen.focus();
    });
    function stopAndSave() {
        if (pending || savingMedia) return;
        if (recoveringMedia) {
            void Module.flushMedia(0, true).then(ok => { if (ok) Module.machineStopped(); });
            return;
        }
        pending = { slot: 9 };
        if (paused) debugCommand = 2;
        mount.disabled = true;
        status.textContent = "メディアを保存してエミュを終了します。";
    }
    returnSetup.addEventListener("click", stopAndSave);
    saveExit.addEventListener("click", stopAndSave);

    async function selectRunningDisk(target) {
        mount.disabled = true;
        try {
            const { handle, file } = await pickDisk(target);
            await stageMount(target, file, handle);
        } catch (error) {
            if (error.name !== "AbortError") status.textContent = error.message;
            mount.disabled = false;
        }
    }

    async function stageMount(target, file, handle) {
        if (!file) return;
        if (pending || savingMedia || recoveringMedia) {
            status.textContent = "メディアの処理が完了してから選び直してください。";
            return;
        }

        const extension = target <= 4 ? "d88" : target <= 6 ? "hdd" : /\.mzt$/i.test(file.name) ? "mzt" : "wav";
        const path = `/media-${++sequence}.${extension}`;
        mount.disabled = true;
        try {
            status.textContent = `${file.name} を読み込み中です。`;
            const bytes = new Uint8Array(await file.arrayBuffer());
            Module.FS.writeFile(path, bytes, { canOwn: true });
            pending = { slot: target, path, name: file.name, handle, file };
            if (paused) status.textContent = "再開するとメディアを交換します。";
            if (target === 5) Object.assign(pending, { file, bytes });
            screen.focus();
        } catch (error) {
            status.textContent = error.message;
            mount.disabled = false;
        } finally {
            mediaFile.value = "";
        }
    }
    mediaFile.addEventListener("change", () => stageMount(Number(slot.value), mediaFile.files[0]));
    screen.addEventListener("contextmenu", event => event.preventDefault());
})();
