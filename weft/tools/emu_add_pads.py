import sys
p=sys.argv[1]; s=open(p).read()
if 'id="lkpads"' in s: sys.exit(0)
html='''<section id="lkpads" aria-label="Module pads (the Launchkey's 16 pads)">
<div class="lkrow"></div><div class="lkrow"></div>
<p class="lknote">Module pads: tap one for its page, tap again for its next page. The FM-1's knobs turn the 8 values.</p>
</section>
<style>
#lkpads{max-width:1000px;margin:10px auto 4px;padding:0 8px}
#lkpads .lkrow{display:grid;grid-template-columns:repeat(8,1fr);gap:6px;margin-bottom:6px}
#lkpads button{font:600 11px/1.1 Barlow,system-ui,sans-serif;letter-spacing:.02em;padding:14px 2px;border-radius:7px;border:1px solid #333;
 background:#1b1b1f;color:#bbb;touch-action:manipulation;-webkit-user-select:none;user-select:none}
#lkpads button.on{color:#000}
#lkpads .lknote{font:12px Barlow,system-ui,sans-serif;color:#888;margin:2px 0 0}
</style>
<script type="module">
import { toDevice, fromDevice } from "./parts/midi.js";
const NAMES=["OSC 1","OSC 2","OSC 3","MUTATE","MIXER","FILTER","AMP","ARP","ENV","LFO","MATRIX","MACROS","FX","VOICE","PAGE <","PAGE >"];
/* the Launchkey's palette as the firmware sends it: bright / dim pairs */
const PAL={45:"#3d7bff",47:"#1d3a7a",49:"#a35cff",51:"#4b2a78",9:"#ff8a1e",11:"#7a410e",21:"#2ed36a",23:"#13602f",
 13:"#ffd21e",15:"#7a640e",33:"#26d6d0",35:"#106563",3:"#f2f2f2",1:"#5a5a5a",0:""};
const rows=document.querySelectorAll("#lkpads .lkrow"), btn=[];
NAMES.forEach((n,i)=>{const b=document.createElement("button");b.type="button";b.textContent=n;
  const down=e=>{e.preventDefault();toDevice([0xBE,36+i,127]);b.style.outline="2px solid #fff";};
  const up=e=>{e.preventDefault();toDevice([0xBE,36+i,0]);b.style.outline="";};
  b.addEventListener("pointerdown",down);b.addEventListener("pointerup",up);b.addEventListener("pointercancel",up);
  b.addEventListener("pointerleave",e=>{if(b.style.outline)up(e);});
  rows[i<8?0:1].append(b);btn.push(b);});
fromDevice(m=>{const st=m[0];if((st&0x0f)!==14||((st&0xf0)!==0x90&&(st&0xf0)!==0xb0))return;
  const i=m[1]-36;if(i<0||i>15)return;const c=PAL[m[2]];const b=btn[i];
  if(c){b.style.background=c;b.classList.toggle("on",[45,49,9,21,13,33,3].includes(m[2]));b.style.color=[45,49,9,21,13,33,3].includes(m[2])?"#000":"#ddd";}
  else{b.style.background="";b.style.color="";}});
</script>
'''
s=s.replace('<div class="bar">',html+'<div class="bar">',1)
open(p,'w').write(s)
