import sys
p=sys.argv[1]; s=open(p).read()
if 'id="lkpads"' in s: sys.exit(0)
html='''<section id="lkpads" aria-label="Module pads (the Launchkey's 16 pads)">
<div class="lkrow"></div><div class="lkrow"></div>
<p class="lknote">Module pads: tap one for its page, tap again for its next page. The FM-1's knobs turn the 8 values. Lights: the LIGHTS page (VOICE three times).</p>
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
const NAMES=["EXCITER","OBJ A","OBJ B","COUPLE","MIXER","FILTER","AMP","ARP","ENV","LFO","MATRIX","MACROS","FX","VOICE","PAGE <","PAGE >"];
/* the Launchkey's palette as the firmware sends it: bright / dim pairs */
/* the Launchkey's palette as the firmware sends it: bright n, dim n + 2 */
const PAL={1:"#626262",3:"#f6f6f6",5:"#ff2a2a",7:"#661010",9:"#ff8a1e",11:"#66370c",13:"#ffe11e",15:"#665a0c",17:"#9dff2a",19:"#3e6610",21:"#2ee35a",23:"#125a24",33:"#1ee0c8",35:"#0c5950",37:"#1ec8ff",39:"#0c5066",41:"#2a8cff",43:"#103866",45:"#3d5bff",47:"#182466",49:"#9a4dff",51:"#3d1e66",53:"#ff3df0",55:"#661860",57:"#ff2a9a",59:"#66103d",0:""};
const BRIGHT=[5,9,13,17,21,33,37,41,45,49,53,57,3];
const rows=document.querySelectorAll("#lkpads .lkrow"), btn=[];
NAMES.forEach((n,i)=>{const b=document.createElement("button");b.type="button";b.textContent=n;
  const down=e=>{e.preventDefault();toDevice([0xBF,102+i,127]);b.style.outline="2px solid #fff";};
  const up=e=>{e.preventDefault();toDevice([0xBF,102+i,0]);b.style.outline="";};
  b.addEventListener("pointerdown",down);b.addEventListener("pointerup",up);b.addEventListener("pointercancel",up);
  b.addEventListener("pointerleave",e=>{if(b.style.outline)up(e);});
  rows[i<8?0:1].append(b);btn.push(b);});
fromDevice(m=>{const st=m[0];if((st&0x0f)!==15||((st&0xf0)!==0x90&&(st&0xf0)!==0xb0))return;
  const i=m[1]-102;if(i<0||i>15)return;const c=PAL[m[2]];const b=btn[i];
  if(c){b.style.background=c;b.classList.toggle("on",BRIGHT.includes(m[2]));b.style.color=BRIGHT.includes(m[2])?"#000":"#ddd";}
  else{b.style.background="";b.style.color="";}});
</script>
'''
s=s.replace('<div class="bar">',html+'<div class="bar">',1)
open(p,'w').write(s)
