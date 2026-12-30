const assert = require('node:assert/strict');
const vm = require('node:vm');
const html = require('node:fs').readFileSync('web/monitor.html','utf8');
const el = Object.fromEntries([...html.matchAll(/ id="([^"]+)"/g)].map(m=>[m[1],{
    children:[], classList:{toggle(){}}, prepend(){},
}]));
let tones=0, ringing=false, stops=0;
const document={getElementById:id=>el[id],body:{classList:{toggle(){}}},
    createElement:()=>({append(){}}),addEventListener(){}};
const storage=new Map();
const context=vm.createContext({document,AbortController,AbortSignal,clearTimeout,setTimeout:(fn,ms)=>setTimeout(fn,ms).unref(),
    setInterval(){ringing=true},clearInterval(){ringing=false},fetch:()=>new Promise(()=>{}),
    localStorage:{getItem:k=>storage.get(k),setItem:(k,v)=>storage.set(k,v)},
    AudioContext:class {
        state='running';resume(){}
        createGain(){return {gain:{setValueAtTime(){},linearRampToValueAtTime(){}},connect(){}}}
        createOscillator(){return {frequency:{},connect(){},start(){tones++},stop(at){if(at===undefined)stops++}}}
    }});
vm.runInContext(html.split('<script>')[1].split('</script>')[0],context);
(async()=>{
 const s={online:true,now:1000,synced:990,alert:{id:'old',at:500}};
 context.apply(s);
 assert.equal(el.title.textContent,'Waiting for hub');
 assert.equal(el.alert.hidden,true);
 await el.sound.onclick();
 const a={...s,alert:{id:'new',at:999}};
 context.apply(a);
 assert.equal(el.alert.hidden,false);
 assert.equal(tones,1);
 assert.equal(ringing,true);
 el.ack.onclick();
 assert.equal(ringing,false);
 assert.equal(stops,1);
 context.apply(a);
 assert.equal(el.alert.hidden,true);
 const b={...a,alert:{id:'next',at:1000},alarm:{id:'siren',value:1},door:{value:1}};
 context.apply(b);
 assert.equal(tones,2);
 el.ack.onclick();
 assert.equal(el.alarm.textContent,'Active · last known');
 assert.equal(el.alert.hidden,false);
 context.paint(null);
 assert.equal(el.link.textContent,'Disconnected');
 assert.equal(el.alert.hidden,false);
 context.apply({...b,alarm:{id:'off',value:0},motion:{id:'m',at:999},door:{value:0}});
 assert.equal(el.door.textContent,'Closed');
 assert.equal(el.alert.hidden,true);
 const warning={id:'first',at:999,value:'WARNING: motion detected'};
 context.apply({...s,warning});
 assert.equal(el.title.textContent,'Sensor warning');
 assert.match(el.alert.textContent,/motion detected/);
 assert.equal(tones,3);
 el.ack.onclick();
 context.apply({...s,warning});
 assert.equal(el.alert.hidden,true);
 context.apply({...s,warning:{...warning,id:'second',value:'WARNING: loud noise detected'}});
 assert.equal(tones,4);
 assert.match(el.alert.textContent,/loud noise/);
 const off={id:'reset',at:1001,value:0};
 context.apply({...s,warning:{...warning,id:'second'},alarm:off});
 assert.equal(el.ack.hidden,true);
 assert.equal(vm.runInContext('pending',context),false);
 const camera={id:'camera',at:1002,value:'WARNING: person detected (camera)'};
 const active={...s,now:1002,warning:camera,alarm:{...camera,value:1}};
 context.apply(active);
 assert.equal(tones,5);
 assert.equal(el.ack.hidden,false);
 assert.equal(ringing,true);
 const before=stops;
 context.apply({...active,alarm:{id:'button',at:1003,value:0}});
 assert.equal(ringing,false);
 assert.equal(stops,before+1);
 assert.equal(el.alert.hidden,true);
 assert.equal(vm.runInContext('pending',context),false);
 context.apply({...active,alarm:off,warning:{...camera,id:'fresh'}});
 assert.equal(tones,6);
 el.ack.onclick();
 assert.equal(el.alert.hidden,true);
 context.apply({...s,alert:{id:'replayed',at:999},alarm:off});
 assert.equal(tones,6);
 // Finish older downloads first and verify they never take the main preview.
 const waiting=new Map(),revoked=[];
 context.fetch=path=>new Promise(resolve=>waiting.set(path.split('/').pop(),resolve));
 context.URL={createObjectURL:id=>'blob:'+id,revokeObjectURL:url=>revoked.push(url)};
 context.Image=class{async decode(){}};
 document.createElement=()=>({append(){},setAttribute(){},focus(){}});
 el.frame.removeAttribute=()=>{delete el.frame.src};
 el.thumbnails.replaceChildren=function(){this.children=[]};
 el.thumbnails.append=function(button){this.children.push(button)};
 const gallery=(...ids)=>context.apply({...s,photos:ids.map(id=>({id,at:Number(id)}))});
 async function deliver(id){
  waiting.get(id)({ok:true,blob:async()=>id});
  await new Promise(resolve=>setImmediate(resolve));
 }
 gallery('3','2','1');
 await deliver('1');
 await deliver('2');
 assert.equal(el.frame.hidden,true);
 await deliver('3');
 assert.equal(el.frame.src,'blob:3');
 el.thumbnails.children[1].onclick();
 assert.equal(el.frame.src,'blob:2');
 gallery('3','2','1');
 assert.equal(el.frame.src,'blob:2');
 gallery('4','3','2');
 await deliver('4');
 assert.equal(el.frame.src,'blob:4');
 assert.equal(el.thumbnails.children.length,3);
 assert.deepEqual(revoked,['blob:1']);
 el.cameraButton.onclick();
 gallery('5','4','3');
 await deliver('5');
 assert.equal(el.camera.hidden,true);
 el.cameraButton.onclick();
 assert.equal(el.frame.src,'blob:5');
 console.log('Live monitor tests passed');
})();
