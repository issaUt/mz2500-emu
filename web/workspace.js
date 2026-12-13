(() => {
    'use strict';
    const bar=document.querySelector('.workspace-tabs');
    const tabs=[...bar.querySelectorAll('[role=tab]')];
    const panels=new Map(tabs.map(tab=>[tab.dataset.workspace,document.getElementById(tab.getAttribute('aria-controls'))]));
    const frame=document.getElementById('slash-install-frame');
    let loaded=false,observer;
    function fit(){
        if(panels.get('disk').hidden||!frame.contentDocument?.body)return;
        frame.style.height=Math.max(420,Math.ceil(frame.contentDocument.body.getBoundingClientRect().height+12))+'px';
    }
    frame.addEventListener('load',()=>{
        observer?.disconnect();
        if(frame.contentDocument?.body){observer=new ResizeObserver(fit);observer.observe(frame.contentDocument.body);fit();}
    });
    function activate(view,updateUrl=true){
        if(!panels.has(view))view='emulator';
        for(const tab of tabs){const active=tab.dataset.workspace===view;tab.setAttribute('aria-selected',String(active));tab.tabIndex=active?0:-1;}
        for(const [name,panel] of panels)panel.hidden=name!==view;
        document.body.classList.toggle('workspace-tool-active',view!=='emulator');
        if(view==='disk'&&!loaded){frame.src=frame.dataset.src;loaded=true;}
        if(updateUrl)history.replaceState(null,'',view==='emulator'?location.pathname+location.search:'#'+view);
        document.dispatchEvent(new CustomEvent('workspaceviewchange',{detail:{view}}));
        requestAnimationFrame(()=>{fit();if(view==='emulator')window.dispatchEvent(new Event('resize'));});
    }
    function bind(tab){
        tab.addEventListener('click',()=>activate(tab.dataset.workspace));
        tab.addEventListener('keydown',event=>{
            const index=tabs.indexOf(tab);let next;
            if(event.key==='ArrowRight')next=(index+1)%tabs.length;
            else if(event.key==='ArrowLeft')next=(index+tabs.length-1)%tabs.length;
            else if(event.key==='Home')next=0;
            else if(event.key==='End')next=tabs.length-1;
            else return;
            event.preventDefault();activate(tabs[next].dataset.workspace);tabs[next].focus();
        });
    }
    tabs.forEach(bind);
    for(const link of document.querySelectorAll('[data-workspace-link]'))link.addEventListener('click',event=>{event.preventDefault();activate(link.dataset.workspaceLink);});
    window.addEventListener('hashchange',()=>activate(location.hash.slice(1),false));
    activate(location.hash.slice(1)||'emulator',false);
})();
