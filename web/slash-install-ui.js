(() => {
    'use strict';
    const $=id=>document.getElementById(id);
    const form=$('install-form'), route=$('install-route'), input=$('basic-disk');
    const button=$('generate'), status=$('status'), result=$('result'), download=$('download');
    const payloadUrl=document.currentScript.dataset.payload;
    if(new URLSearchParams(location.search).has('embedded'))document.body.classList.add('embedded');
    const modes={
        basic:['SLASH_BOOT.D88','BASIC-M25 V2の標準2DDからALGOを残して作成します。','FD1にセットし、MZ-2500モードでFDD起動してください。'],
        sub:['BASIC_SLASH.D88','作成に元ディスクは不要です。実行にはBASIC-M25が必要です。','BASIC-M25起動後にFD1をこのディスクに交換し、RUN "FD1:StartSlash.bas" を実行してください。'],
        commands:['SLASH_CMD.D88','外部コマンドだけを収録するデータディスクです。','起動済みのslashからディスクの bin/ を参照してください。'],
    };
    let bundle, url, revision=0, preview;
    const checks=()=>Array.from($('commands').querySelectorAll('input'));
    function reset(){
        revision++;
        result.hidden=true;
        if(url)URL.revokeObjectURL(url);
        url=null;preview=null;download.removeAttribute('href');
        button.disabled=true;status.textContent='';$('capacity').hidden=true;
    }
    async function update(){
        reset();
        const id=revision,mode=route.value;
        $('description').textContent=modes[mode][1];
        $('basic-source').hidden=mode!=='basic';
        if(!bundle)return;
        const preset=$('preset').value;
        $('commands').hidden=preset!=='custom';
        const selected=new Set(checks().filter(c=>c.checked).map(c=>c.value));
        const entries=mode==='basic'?bundle.entries.slice():mode==='sub'?bundle.sub.filter(allowed):[];
        const folders=[];
        if(mode==='basic'){
            for(const [name,files] of Object.entries(bundle.languages||{})){
                if(preset==='standard'||(preset==='custom'&&selected.has('bin/'+name))){
                    entries.push(...files);
                    folders.push(name==='slang'?'slang/samples/・slang/lib/':'fuzzy/samples/');
                }
            }
        }
        $('folders').textContent=folders.length?'同時に収録　'+folders.join('・'):'';
        $('folders').hidden=!folders.length;
        const extra=mode!=='basic'?bundle.entries.filter(e=>e.path.startsWith('bin/')):[];
        for(const e of extra.concat(bundle.optional||[])){
            if(!allowed(e))continue;
            if(e.mode!==1){
                if(preset!=='custom'||selected.has('bin/error'))entries.push(e);
            }else if(preset==='standard'||(preset==='custom'?selected.has(e.path):extra.includes(e)))entries.push(e);
        }
        $('count').textContent=entries.filter(e=>e.path.startsWith('bin/')&&e.mode===1).length+' コマンド';
        if(mode==='basic'&&!input.files.length)return;
        if(!entries.some(e=>e.path.startsWith('bin/')&&e.mode===1)){status.textContent='コマンドを選択してください。';return;}
        try{
            if(!crypto.subtle)throw Error('HTTPSまたはlocalhostで開いてください。');
            const file=input.files[0];
            if(mode==='basic'&&file.size!==slashInstall.size)throw Error('標準2DDの単一D88を選んでください。');
            const bytes=mode==='basic'?new Uint8Array(await file.arrayBuffer()):null;
            if(id!==revision)return;
            const output=await slashInstall.create(bytes,{...bundle,entries},{route:mode});
            if(id!==revision)return;
            preview=output.bytes;
            $('capacity').hidden=false;
            $('meter').value=output.report.usedKB;
            $('usage').textContent=output.report.usedKB+' / 640 KB 使用';
            button.disabled=false;
        }catch(e){if(id===revision)status.textContent=e.message;}
    }
    function allowed(e){
        return route.value!=='sub'||e.path.toLowerCase()!=='bin/sys';
    }
    function choose(){
        $('commands').replaceChildren();
        $('preset').value=route.value==='basic'?'standard':'base';
        const apps=route.value==='basic'?Object.values(bundle.languages||{}).map(files=>files[0]):[];
        for(const e of bundle.entries.concat(bundle.optional||[],apps).filter(e=>allowed(e)&&e.mode===1&&e.path.startsWith('bin/')).sort((a,b)=>a.path.localeCompare(b.path))){
            const label=document.createElement('label'), c=document.createElement('input');
            c.type='checkbox';c.value=e.path;c.checked=bundle.entries.includes(e)||apps.includes(e);
            c.disabled=bundle.entries.includes(e)&&route.value!=='commands';
            label.append(c,e.path.slice(4));$('commands').append(label);
        }
        update();
    }
    form.addEventListener('change',e=>e.target===route?choose():update());
    form.addEventListener('submit',event=>{
        event.preventDefault();if(!preview||button.disabled)return;
        if(url)URL.revokeObjectURL(url);
        url=URL.createObjectURL(new Blob([preview],{type:'application/octet-stream'}));
        const [name,,hint]=modes[route.value];
        download.href=url;download.download=name;download.textContent=name+' を保存';
        $('hint').textContent=hint;result.hidden=false;status.textContent='作成と検査が完了しました。';
    });
    (async()=>{
        try{
            const response=await fetch(payloadUrl,{cache:'no-store'});
            if(!response.ok)throw Error('収録データを取得できません。');
            bundle=await response.json();
            if(bundle.schema!==1||!Array.isArray(bundle.entries))throw Error('収録データが不正です。');
            if(!bundle.sub)route.querySelector('[value=sub]').disabled=true;
            $('version').textContent='slash '+bundle.version;
            route.disabled=false;choose();
        }catch(e){status.textContent=e.message;}
    })();
})();

