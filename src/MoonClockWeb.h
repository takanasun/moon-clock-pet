#pragma once

#include <Arduino.h>

// Phone-browser page for the moon clock pet: encyclopedia, souvenirs, mood graph.
// Served at /pet; data comes from /api/pet and /api/pet/sprite?id=N.
static const char kPetPageHtml[] PROGMEM = R"HTML(<!doctype html><html lang="ja"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Moon Clock Pet</title>
<style>
body{margin:0;background:#101222;color:#eef2fa;font-family:sans-serif}
main{max-width:560px;margin:0 auto;padding:16px}
h1{font-size:20px;margin:4px 0 12px}h2{font-size:15px;margin:22px 0 8px;color:#9aa4c4}
.card{background:#1b2040;border-radius:12px;padding:12px;margin-bottom:12px}
.row{display:flex;gap:12px;align-items:center;flex-wrap:wrap}.big{font-size:28px;font-weight:bold}
.muted{color:#8890ad;font-size:13px}
canvas#g{width:100%;height:170px;background:#141830;border-radius:8px;display:block}
#dex{display:grid;grid-template-columns:repeat(4,1fr);gap:8px}
.cell{background:#141830;border-radius:10px;padding:6px 4px;text-align:center;font-size:11px;min-height:86px}
.cell canvas{width:64px;height:64px;image-rendering:pixelated}
.cell.no canvas{filter:brightness(0) opacity(.25)}.cell.no span{color:#5d6584}
.chips{display:flex;flex-wrap:wrap;gap:6px}.chip{background:#141830;border-radius:14px;padding:5px 10px;font-size:13px}
.chip.no{color:#5d6584}.chip.on{background:#3a3260}
#chg{position:absolute;opacity:0}
</style></head><body><main>
<h1>Moon Clock Pet</h1>
<div class="card"><div class="row"><div><div class="muted">いまのきげん</div><div class="big" id="mood">--</div></div>
<div><div class="muted">いまのペット</div><div class="big" id="cur" style="font-size:18px">--</div></div>
<div><div class="muted">きょうのほすう</div><div class="big" id="steps" style="font-size:18px">--</div></div></div></div>
<h2>きげんのグラフ（7日間）</h2>
<div class="card"><canvas id="g" width="520" height="170"></canvas><div class="muted" id="gnote"></div></div>
<h2>ずかん <span id="dexc"></span></h2><div id="dex"></div>
<h2>おみやげ <span id="svc"></span></h2><div class="chips" id="sv"></div>
</main><script>
var N=["Clawd","うさぎ","ロボ","ひつじ","くま","コウモリ","キノコ","ドクロねこ","あかパーカー","むらさきパーカー","ちびゴースト","レッサーパンダ","プリン","ハリネズミ","おにぎり","ブリキのロボット","みず H2O","二酸化炭素 CO2","窒素 N2","塩化水素 HCl","水酸化ナトリウム NaOH","アンモニア NH3","ベンゼン C6H6","過酸化水素 H2O2","シュウ酸エステル","しょうのう","エタノール","オゾン O3","フラーレン C60","硫化水素 H2S","硝酸カリウム","水晶 SiO2"];
var S=["みかん","どんぐり","ひまわり","かいがら","ほしのかけら","よつばのクローバー","きれいないし","とりのはね","きっぷ","おはな","すず","ふうりん"];
function b64(s){var b=atob(s),a=new Uint8Array(b.length);for(var i=0;i<b.length;i++)a[i]=b.charCodeAt(i);return a}
function c565(v){return[((v>>11)&31)*255/31,((v>>5)&63)*255/63,(v&31)*255/31]}
function drawSprite(cv,d){cv.width=d.w;cv.height=d.h;var x=cv.getContext('2d'),im=x.createImageData(d.w,d.h);
 if(d.rgb){var r=b64(d.rgb);for(var i=0;i<d.w*d.h;i++){var v=r[2*i]|(r[2*i+1]<<8);if(v==0xFFFF)continue;var c=c565(v);im.data.set([c[0],c[1],c[2],255],4*i)}}
 else{var p=b64(d.idx);for(var i=0;i<d.w*d.h;i++){if(!p[i])continue;var c=c565(d.pal[p[i]]);im.data.set([c[0],c[1],c[2],255],4*i)}}
 x.putImageData(im,0,0)}
function graph(d){var cv=document.getElementById('g'),x=cv.getContext('2d'),W=cv.width,H=cv.height;
 var bands=[[0,20,'#2a2630'],[20,40,'#3a2c5a'],[40,60,'#4a3626'],[60,80,'#4a4420'],[80,100,'#4a2a3c']];
 bands.forEach(function(b){x.fillStyle=b[2];x.fillRect(0,H-b[1]*H/100,W,(b[1]-b[0])*H/100)});
 var h=d.hist,n=h.length;if(!n){document.getElementById('gnote').textContent='まだデータがありません（30分ごとに記録します）';return}
 x.strokeStyle='#ffd682';x.lineWidth=2;x.beginPath();
 for(var i=0;i<n;i++){var px=W-(n-1-i)*W/336-2,py=H-h[i]*H/100;if(i==0)x.moveTo(px,py);else x.lineTo(px,py)}x.stroke();
 x.fillStyle='#9aa4c4';x.font='11px sans-serif';
 var end=d.histEnd*1000;for(var k=0;k<7;k++){var px=W-k*48*W/336;x.fillStyle='rgba(255,255,255,.12)';x.fillRect(px-1,0,1,H);
  if(end){var t=new Date(end-k*86400000);x.fillStyle='#9aa4c4';x.fillText((t.getMonth()+1)+'/'+t.getDate(),Math.max(2,px-30),H-4)}}
 document.getElementById('gnote').textContent='きげん0〜100（下から 黒・むらさき・オレンジ・きいろ・ピンク）'}
function dexInit(d){var box=document.getElementById('dex'),seen=0;
 for(var i=0;i<32;i++){var on=(d.dex>>>i)&1;if(on)seen++;var c=document.createElement('div');c.className='cell'+(on?'':' no');
  var cv=document.createElement('canvas');cv.width=64;cv.height=64;c.appendChild(cv);var sp=document.createElement('span');sp.textContent=on?N[i]:'???';c.appendChild(sp);box.appendChild(c);cv.dataset.id=i}
 document.getElementById('dexc').textContent=seen+'/32';
 var cvs=box.querySelectorAll('canvas'),k=0;(function nx(){if(k>=cvs.length)return;var cv=cvs[k++];
  fetch('/api/pet/sprite?id='+cv.dataset.id).then(function(r){return r.json()}).then(function(s){drawSprite(cv,s);nx()}).catch(nx)})()}
function svInit(d){var box=document.getElementById('sv'),got=0;for(var i=0;i<12;i++){var on=(d.sv>>i)&1;if(on)got++;
 var s=document.createElement('span');s.className='chip '+(on?'on':'no');s.textContent=on?S[i]:'???';box.appendChild(s)}
 document.getElementById('svc').textContent=got+'/12'}
fetch('/api/pet').then(function(r){return r.json()}).then(function(d){
 document.getElementById('mood').textContent=Math.round(d.mood);document.getElementById('cur').textContent=N[d.pet]||'--';
 document.getElementById('steps').textContent=d.steps+' / '+d.goal;graph(d);dexInit(d);svInit(d)}).catch(function(){document.getElementById('gnote').textContent='読み込めませんでした'});
</script></body></html>)HTML";
