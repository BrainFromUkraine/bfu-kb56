// SPDX-FileCopyrightText: 2026 BFU Electronics LTD
// SPDX-License-Identifier: Apache-2.0
//
// Web page served by the ESP32-S3 flasher at http://192.168.4.1: edit the keyboard layout,
// save it to the keyboard, update the firmware. Self-contained, works without internet.
#pragma once

static const char WEB_UI[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>BFU-KB56 Layout</title>
<style>
:root{--bg:#f4f5f2;--panel:#fff;--fg:#1d2321;--mute:#66706b;--line:#d6dad5;--key:#fbfbfa;--keyfix:#e3e6e2;
--acc:#1f6f5c;--acc2:#e8f2ee;--chg:#c77d12;--err:#b3261e;--ok:#1f6f5c}
@media (prefers-color-scheme:dark){:root{--bg:#121514;--panel:#1b1f1d;--fg:#e6ebe8;--mute:#93a09a;--line:#2f3633;
--key:#232826;--keyfix:#181b1a;--acc:#5cc4a6;--acc2:#1d302a;--chg:#e9a540;--err:#f2867e;--ok:#5cc4a6}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:980px;margin:0 auto;padding:16px}
h1{font-size:20px;margin:0 0 2px}
.sub{color:var(--mute);font-size:13px;margin-bottom:14px}
.bar{display:flex;flex-wrap:wrap;gap:8px;margin:12px 0}
button,select,input[type=text]{font:inherit;color:inherit}
button{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:7px 12px;cursor:pointer}
button.pri{background:var(--acc);border-color:var(--acc);color:var(--bg);font-weight:600}
button:disabled{opacity:.45;cursor:default}
.tabs{display:flex;gap:4px;margin:6px 0 10px}
.tabs button{border-radius:8px 8px 0 0;border-bottom:none}
.tabs button.on{background:var(--acc2);border-color:var(--acc);font-weight:600}
.kbwrap{overflow-x:auto;background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:12px}
.kb{display:grid;grid-template-columns:repeat(12,minmax(46px,1fr));gap:6px;min-width:600px}
.k{position:relative;height:56px;border:1px solid var(--line);border-radius:8px;background:var(--key);
padding:4px 6px;cursor:pointer;overflow:hidden;text-align:left}
.k .hi{font-size:12px;color:var(--mute);display:block;height:16px;white-space:nowrap}
.k .lo{font-size:18px;display:block;white-space:nowrap}
.k.fix{background:var(--keyfix);cursor:default;color:var(--mute)}
.k.fix .lo{font-size:13px}
.k.sel{outline:2px solid var(--acc);outline-offset:1px}
.k.chg::after{content:"";position:absolute;top:5px;right:5px;width:7px;height:7px;border-radius:50%;background:var(--chg)}
.k.caps .lo{text-decoration:underline dotted;text-underline-offset:3px}
.k.down{background:var(--acc);border-color:var(--acc);color:var(--bg)}
.k.down .hi{color:var(--bg)}
.k.ok{border-color:var(--ok);box-shadow:inset 0 0 0 1px var(--ok)}
.k.ok::before{content:"✓";position:absolute;right:6px;bottom:3px;font-size:12px;color:var(--ok)}
.k.down::before{color:var(--bg)}
.test{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:14px;margin-top:12px}
.test h2{font-size:16px;margin:0 0 6px}
.typed{min-height:60px;max-height:160px;overflow:auto;white-space:pre-wrap;word-break:break-all;font-size:18px;
background:var(--bg);border:1px solid var(--line);border-radius:8px;padding:8px 10px;margin-top:8px}
.typed .sp{color:var(--acc);font-size:13px}
button.on{background:var(--acc2);border-color:var(--acc);font-weight:600}
.legend{color:var(--mute);font-size:12px;margin-top:8px;display:flex;flex-wrap:wrap;gap:14px}
.dot{display:inline-block;width:7px;height:7px;border-radius:50%;background:var(--chg);margin-right:4px}
.ed{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:14px;margin-top:12px}
.ed h2{font-size:16px;margin:0 0 10px}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:8px 0}
.row label.l{width:120px;color:var(--mute)}
input[type=text]{width:110px;padding:6px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg)}
select{padding:6px;border:1px solid var(--line);border-radius:6px;background:var(--bg)}
.msg{min-height:22px;margin:8px 0;font-size:14px}
.msg.err{color:var(--err)}.msg.ok{color:var(--ok)}
pre{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:10px;font-size:12px;
max-height:260px;overflow:auto;white-space:pre-wrap}
.note{color:var(--mute);font-size:13px}
details{margin-top:16px}
</style>
</head>
<body>
<main>
<h1>BFU-KB56 layout</h1>
<div class="sub" id="info">Connecting to the keyboard…</div>

<div class="bar">
<button id="bRead">Read from keyboard</button>
<button id="bWrite" class="pri" disabled>Save to keyboard</button>
<button id="bDefault">Factory layout</button>
<button id="bExport" disabled>Export file</button>
<button id="bImport">Import file</button>
<button id="bTest">Key test</button>
<input type="file" id="fImport" accept=".json,application/json" hidden>
</div>
<div class="msg" id="msg"></div>

<div class="tabs" id="tabs"></div>
<div class="kbwrap"><div class="kb" id="kb"></div></div>
<div class="legend">
<span>Small: with Shift · large: without</span>
<span><u style="text-decoration-style:dotted">Underlined</u>: Caps Lock acts as Shift</span>
<span><span class="dot"></span>Changed, not saved yet</span>
<span>Grey keys are fixed</span>
</div>

<div class="test" id="test" hidden>
<h2>Key test</h2>
<div class="note">Press the keys on the keyboard: each lights up here while it is held and gets a ✓ once it worked.
Hold Shift, Ctrl, Alt or Fn together with another key to check them.</div>
<div class="row"><b id="tCount"></b><span class="note" id="tState"></span><button id="bTReset">Clear</button></div>
<div class="typed" id="typed"></div>
</div>

<div class="ed" id="ed" hidden>
<h2 id="edT"></h2>
<div class="row"><label class="l">Without Shift</label><select id="tLo"></select><input type="text" id="vLo" maxlength="12"><span id="sLo"></span></div>
<div class="row"><label class="l">With Shift</label><select id="tHi"></select><input type="text" id="vHi" maxlength="12"><span id="sHi"></span></div>
<div class="row"><label class="l"></label><label><input type="checkbox" id="cCaps"> Caps Lock acts as Shift on this key (letters)</label></div>
<div class="row"><label class="l"></label><button id="bApply" class="pri">Apply</button><button id="bUndo">Undo changes to this key</button></div>
<div class="note">Character: type it, or its code as U+0105. The change is kept here until you press “Save to keyboard”.</div>
</div>

<details>
<summary>Firmware update</summary>
<p class="note" id="fwNote"></p>
<div class="bar"><button id="bFw">Update the keyboard firmware</button><button id="bFwYes" class="pri" hidden>Yes, update now</button></div>
<pre id="fwLog" hidden></pre>
</details>
</main>
<script>
"use strict";
const SPECIAL=0x80000000,MOD=0x40000000,APOS=0x20000000,CAPS=0x10000000;
const LAYER_NAMES=["UA","UA + Shift","EN","EN + Shift","Fn","Fn + Shift"];
const FILE_LAYERS=["ua","ua_shift","en","en_shift","fn","fn_shift"];
const FIXED=new Set([36,48,49,50,51]),NOKEY=new Set([52,54,55,56]);
const KEYNAME=["` / ʼ","1","2","3","4","5","6","7","8","9","0","Backspace","Q / Й","W / Ц","E / У","R / К","T / Е","Y / Н","U / Г","I / Ш","O / Щ","P / З","[ / Х","] / Ї","A / Ф","S / І","D / В","F / А","G / П","H / Р","J / О","K / Л","L / Д","; / Ж","' / Є","Enter","Shift","Z / Я","X / Ч","C / С","V / М","B / И","N / Т","M / Ь",", / Б",". / Ю","↑","/ (.)","Fn","Ctrl","Alt","Language","","Space","","","","←","↓","→"];
const SPNAME={1:"↑",2:"↓",3:"←",4:"→",5:"Home",6:"End",7:"PgUp",8:"PgDn",0x20:"Lang",0x21:"Caps",0x22:"☀"};
for(let i=0;i<12;i++)SPNAME[0x10+i]="F"+(i+1);
const CTRL={8:"⌫",9:"Tab",10:"Enter",27:"Esc",127:"Del",32:"Space"};
const MODNAME={1:"Shift",2:"Ctrl",4:"Alt",8:"Fn"};
// choices for the type selector: value -> label
const CHOICES=[["ch","Character"],["none","Nothing"],["a"+APOS,"ʼ apostrophe (host setting)"]];
for(const c of [10,8,9,27,127,32])CHOICES.push(["a"+c,CTRL[c]]);
for(const c of [1,2,3,4,5,6,7,8])CHOICES.push(["a"+((SPECIAL|c)>>>0),SPNAME[c]]);
for(let i=0;i<12;i++)CHOICES.push(["a"+((SPECIAL|(0x10+i))>>>0),"F"+(i+1)]);

let kbMap=null,edMap=null,tab=0,sel=-1,status=null;
let testing=false,tested=new Set(),down=new Set(),modDown=0,typed=[];
const MODPOS={1:36,2:49,4:50,8:48};
const $=id=>document.getElementById(id);

function msg(t,cls){const m=$("msg");m.textContent=t;m.className="msg"+(cls?" "+cls:"");}
function idx(layer,pos){return layer*60+pos;}
function strip(a){return (a&~CAPS)>>>0;}
function label(a){
  a=strip(a);
  if(a===0)return "";
  if(a===APOS)return "ʼ";
  if(a&SPECIAL)return SPNAME[a&0xff]||"?";
  if(a&MOD)return MODNAME[a&0xff]||"Mod";
  if(CTRL[a])return CTRL[a];
  return String.fromCodePoint(a);
}
function editable(pos){return !FIXED.has(pos)&&!NOKEY.has(pos);}

function drawTabs(){
  const t=$("tabs");t.innerHTML="";
  ["UA","EN","Fn"].forEach((n,i)=>{const b=document.createElement("button");b.textContent=n;
    if(i===tab)b.className="on";b.onclick=()=>{tab=i;drawTabs();drawKb();openEd(sel);};t.appendChild(b);});
}
function drawKb(){
  const kb=$("kb");kb.innerHTML="";
  const lo=tab*2,hi=tab*2+1;
  for(let pos=0;pos<60;pos++){
    if(NOKEY.has(pos)){continue;}
    const d=document.createElement("div");d.className="k";d.dataset.pos=pos;
    if(pos===53)d.style.gridColumn="span 5";
    if(testing){if(tested.has(pos))d.classList.add("ok");if(down.has(pos))d.classList.add("down");}
    if(!edMap){d.innerHTML='<span class="hi"></span><span class="lo">·</span>';kb.appendChild(d);continue;}
    const a=edMap[idx(lo,pos)],b=edMap[idx(hi,pos)];
    const hiT=label(b),loT=label(a);
    d.innerHTML='<span class="hi"></span><span class="lo"></span>';
    d.firstChild.textContent=hiT!==loT?hiT:"";d.lastChild.textContent=loT;
    if(!editable(pos)){d.classList.add("fix");d.title="Fixed key";}
    else{
      if(a&CAPS)d.classList.add("caps");
      if(kbMap&&(edMap[idx(lo,pos)]!==kbMap[idx(lo,pos)]||edMap[idx(hi,pos)]!==kbMap[idx(hi,pos)]))d.classList.add("chg");
      if(pos===sel&&!testing)d.classList.add("sel");
      d.onclick=()=>{if(testing)return;sel=pos;drawKb();openEd(pos);};
    }
    kb.appendChild(d);
  }
  const changed=kbMap&&edMap&&edMap.some((v,i)=>v!==kbMap[i]);
  $("bWrite").disabled=!changed||!status||!status.keymap;
  $("bExport").disabled=!edMap;
}

function fillSel(s){s.innerHTML="";for(const[v,l]of CHOICES){const o=document.createElement("option");o.value=v;o.textContent=l;s.appendChild(o);}}
function setField(which,a){
  a=strip(a);const s=$("t"+which),v=$("v"+which);
  if(a===0){s.value="none";}
  else if(a&SPECIAL||a===APOS||CTRL[a]){s.value="a"+a;}
  else{s.value="ch";}
  v.value=s.value==="ch"?String.fromCodePoint(a):"";
  v.hidden=s.value!=="ch";
}
function readField(which){
  const s=$("t"+which).value;
  if(s==="none")return 0;
  if(s!=="ch")return Number(s.slice(1))>>>0;
  const t=$("v"+which).value.trim();
  const m=/^U\+([0-9a-f]{1,6})$/i.exec(t);
  let cp;
  if(m)cp=parseInt(m[1],16);
  else{const cps=[...t];if(cps.length!==1)throw new Error("Enter exactly one character for “"+(which==="Lo"?"Without":"With")+" Shift”.");cp=cps[0].codePointAt(0);}
  if(!(cp>0&&cp<=0x10FFFF)||(cp>=0xD800&&cp<=0xDFFF))throw new Error("Not a valid character code.");
  return cp;
}
function autoCaps(){
  try{const a=readField("Lo"),b=readField("Hi");
    const isCh=x=>x>0&&x<=0x10FFFF&&!CTRL[x]&&x!==APOS;
    if(isCh(a)&&isCh(b)){const l=String.fromCodePoint(a),u=String.fromCodePoint(b);$("cCaps").checked=l!==u&&l.toUpperCase()===u;}
    else $("cCaps").checked=false;
  }catch(e){}
}
function openEd(pos){
  if(testing||pos<0||!edMap||!editable(pos)){$("ed").hidden=true;return;}
  $("ed").hidden=false;
  $("edT").textContent="Key "+KEYNAME[pos]+" · layer "+["UA","EN","Fn"][tab];
  const lo=edMap[idx(tab*2,pos)],hi=edMap[idx(tab*2+1,pos)];
  setField("Lo",lo);setField("Hi",hi);$("cCaps").checked=!!(lo&CAPS);
}
for(const w of ["Lo","Hi"]){
  fillSel($("t"+w));
  $("t"+w).onchange=()=>{$("v"+w).hidden=$("t"+w).value!=="ch";if($("t"+w).value==="ch"){$("v"+w).value="";$("v"+w).focus();}autoCaps();};
  $("v"+w).oninput=autoCaps;
}
$("bApply").onclick=()=>{
  try{
    let a=readField("Lo"),b=readField("Hi");
    if($("cCaps").checked)a=(a|CAPS)>>>0;
    edMap[idx(tab*2,sel)]=a;edMap[idx(tab*2+1,sel)]=b;
    msg("Changed "+KEYNAME[sel]+". Press “Save to keyboard” to keep it.","");drawKb();openEd(sel);
  }catch(e){msg(e.message,"err");}
};
$("bUndo").onclick=()=>{if(!kbMap)return;for(const l of [tab*2,tab*2+1])edMap[idx(l,sel)]=kbMap[idx(l,sel)];openEd(sel);drawKb();};

async function api(path,opt){
  const r=await fetch(path,opt);const j=await r.json();
  if(!r.ok||j.ok===false)throw new Error(j.msg||("HTTP "+r.status));
  return j;
}
async function loadStatus(){
  try{
    status=await api("/api/status");
    let t;
    if(!status.found)t="Keyboard not found at I2C 0x5E. Check the J1 cable, then press “Read from keyboard”.";
    else{
      t="Keyboard protocol "+status.proto+" · "+(status.keymap?(status.custom?"your layout is active":"factory layout is active"):"this firmware has no layout editor, update it below");
    }
    $("info").textContent=t+" · flasher holds firmware v"+status.fw;
    $("fwNote").textContent="Writes firmware v"+status.fw+" to the keyboard over J1 in a few seconds. Your saved layout stays. Do not disconnect the keyboard while it runs.";
  }catch(e){$("info").textContent="No answer from the ESP32: "+e.message;}
}
async function readKb(){
  msg("Reading…");
  try{
    await loadStatus();
    if(!status||!status.found)throw new Error("Keyboard not found.");
    if(!status.keymap)throw new Error("The keyboard firmware is older than 1.2. Update it first (Firmware update, below).");
    const j=await api("/api/keymap");
    kbMap=j.km.map(x=>x>>>0);edMap=kbMap.slice();
    msg("Layout read from the keyboard.","ok");drawKb();openEd(sel);
  }catch(e){msg(e.message,"err");}
}
$("bRead").onclick=readKb;
$("bWrite").onclick=async()=>{
  msg("Saving to the keyboard…");$("bWrite").disabled=true;
  try{
    await api("/api/keymap",{method:"POST",headers:{"Content-Type":"text/plain"},body:edMap.join(",")});
    msg("Saved. The keyboard uses your layout now.","ok");
    await readKb();msg("Saved. The keyboard uses your layout now.","ok");
  }catch(e){msg("Not saved: "+e.message,"err");drawKb();}
};
let defArmed=false;
$("bDefault").onclick=async()=>{
  if(!defArmed){defArmed=true;$("bDefault").textContent="Press again to erase your layout";
    setTimeout(()=>{defArmed=false;$("bDefault").textContent="Factory layout";},4000);return;}
  defArmed=false;$("bDefault").textContent="Factory layout";
  msg("Restoring the factory layout…");
  try{await api("/api/default",{method:"POST"});await readKb();msg("Factory layout restored.","ok");}
  catch(e){msg(e.message,"err");}
};
$("bExport").onclick=()=>{
  const layers={};FILE_LAYERS.forEach((n,l)=>layers[n]=edMap.slice(l*60,l*60+60));
  const blob=new Blob([JSON.stringify({type:"bfu-kb56-keymap",version:1,layers},null,1)],{type:"application/json"});
  const a=document.createElement("a");a.href=URL.createObjectURL(blob);a.download="bfu-kb56-layout.json";a.click();
  setTimeout(()=>URL.revokeObjectURL(a.href),1000);
};
$("bImport").onclick=()=>$("fImport").click();
$("fImport").onchange=async()=>{
  const f=$("fImport").files[0];$("fImport").value="";if(!f)return;
  try{
    const j=JSON.parse(await f.text());
    if(j.type!=="bfu-kb56-keymap"||j.version!==1||!j.layers)throw new Error("Not a BFU-KB56 layout file.");
    const m=[];
    for(const n of FILE_LAYERS){const L=j.layers[n];if(!Array.isArray(L)||L.length!==60)throw new Error("Layer “"+n+"” must have 60 entries.");
      for(const v of L){if(!Number.isInteger(v)||v<0||v>0xFFFFFFFF)throw new Error("Bad value in layer “"+n+"”.");m.push(v>>>0);}}
    if(!kbMap){await readKb();if(!kbMap)return;}
    // fixed keys always come from the keyboard
    for(let l=0;l<6;l++)for(let p=0;p<60;p++)if(!editable(p))m[idx(l,p)]=kbMap[idx(l,p)];
    edMap=m;drawKb();openEd(sel);msg("Imported “"+f.name+"”. Check it, then press “Save to keyboard”.","ok");
  }catch(e){msg(e.message,"err");}
};
$("bFw").onclick=()=>{$("bFwYes").hidden=false;};
$("bFwYes").onclick=async()=>{
  $("bFwYes").hidden=true;$("bFw").disabled=true;const log=$("fwLog");log.hidden=false;log.textContent="Updating, about 5 seconds…";
  let ok=false;
  try{const r=await fetch("/api/update",{method:"POST"});const j=await r.json();log.textContent=j.log||"";ok=!!j.ok;}
  catch(e){log.textContent+="\n"+e.message;}
  $("bFw").disabled=false;await readKb();
  msg(ok?"Firmware updated.":"Update failed, see the log.",ok?"ok":"err");
};
// ---- key test: poll the keyboard's events through the ESP32
function evText(ev){
  if(ev[4]){const b=new Uint8Array(ev.slice(4).filter(x=>x));return new TextDecoder().decode(b);}
  return null;
}
function showTyped(){
  const t=$("typed");t.innerHTML="";
  for(const x of typed.slice(-300)){
    if(x.sp){const s=document.createElement("span");s.className="sp";s.textContent="["+x.sp+"]";t.appendChild(s);}
    else t.appendChild(document.createTextNode(x.t));
  }
  t.scrollTop=t.scrollHeight;
}
function showCount(){
  const all=60-NOKEY.size;
  $("tCount").textContent=tested.size+" of "+all+" keys work";
  $("tState").textContent=tested.size===all?"· all keys checked":"";
}
function handleEvent(ev){
  const [type,pos,mods,state]=ev;
  if(pos>59)return;
  // modifiers produce no events of their own: they are seen in the mods byte of other keys
  for(const b of [1,2,4,8])if(mods&b)tested.add(MODPOS[b]);
  modDown=mods;
  if(tab!==2&&tab!==(state&1?0:1)){tab=state&1?0:1;drawTabs();drawKb();}     // labels follow the active language
  if(type===1||type===3){
    tested.add(pos);
    const t=evText(ev);
    // language, Caps Lock and backlight send no release: light them up for a moment only
    if(type===1){down.add(pos);if(t===null&&ev[5]>=0x20)setTimeout(()=>{down.delete(pos);flash();},250);}
    if(t===null){
      const code=ev[5];
      if(code===0x21){tested.add(36);tested.add(48);}             // Caps Lock = Fn + Shift
      typed.push({sp:(SPNAME[code]||("0x"+code.toString(16)))+(code===0x20?(state&1?" UA":" EN"):"")+(code===0x21?(state&2?" on":" off"):"")});
    }
    else if(t==="\b")typed.pop();
    else if(t==="\x7f")typed.push({sp:"Del"});
    else if(t==="\x1b")typed.push({sp:"Esc"});
    else if(t==="\t")typed.push({sp:"Tab"});
    else typed.push({t});
  }else if(type===2){down.delete(pos);}
  if(ev[5]===0x20&&!ev[4])tested.add(51);
}
// held modifiers are shown while another key is down
function flash(){
  const md=new Set();if(down.size)for(const b of [1,2,4,8])if(modDown&b)md.add(MODPOS[b]);
  document.querySelectorAll(".k").forEach(el=>{const p=+el.dataset.pos;
    el.classList.toggle("down",down.has(p)||md.has(p));el.classList.toggle("ok",tested.has(p));});
}
let polling=false;
async function poll(first){
  if(!testing||polling)return;polling=true;
  try{
    const j=await api("/api/events"+(first?"?start=1":""));
    for(const ev of j.ev)handleEvent(ev);
    flash();
    if(j.ev.length){showTyped();showCount();}
    $("tState").textContent=tested.size===60-NOKEY.size?"· all keys checked":"";
  }catch(e){msg("Key test: "+e.message,"err");}
  polling=false;
  if(testing)setTimeout(poll,80);
}
function stopTest(){
  if(!testing)return;testing=false;
  try{navigator.sendBeacon("/api/events?stop=1");}catch(e){}
  $("bTest").classList.remove("on");$("bTest").textContent="Key test";$("test").hidden=true;
  down.clear();drawKb();
}
$("bTest").onclick=()=>{
  if(testing){stopTest();msg("Key test finished.","");return;}
  testing=true;sel=-1;$("ed").hidden=true;$("test").hidden=false;
  $("bTest").classList.add("on");$("bTest").textContent="Stop key test";
  showCount();showTyped();drawKb();msg("Key test running: press the keys on the keyboard.","ok");
  poll(true);
};
$("bTReset").onclick=()=>{tested.clear();down.clear();typed=[];showTyped();showCount();drawKb();};
addEventListener("pagehide",stopTest);
drawTabs();drawKb();readKb();
</script>
</body>
</html>
)HTML";
