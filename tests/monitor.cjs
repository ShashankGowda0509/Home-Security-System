const assert = require('node:assert/strict');
const vm = require('node:vm');
const html = require('node:fs').readFileSync('web/monitor.html','utf8');
const el = Object.fromEntries([...html.matchAll(/ id="([^"]+)"/g)].map(m=>[m[1],{
    children:[], classList:{toggle(){}}, prepend(){},
}]));
let tones=0;
const document={getElementById:id=>el[id],body:{classList:{toggle(){}}},
    createElement:()=>({append(){}}),addEventListener(){}};
const storage=new Map();
const context=vm.createContext({document,AbortController,clearTimeout,setTimeout,
    setInterval(){},clearInterval(){},fetch:()=>new Promise(()=>{}),
    localStorage:{getItem:k=>storage.get(k),setItem:(k,v)=>storage.set(k,v)},
    AudioContext:class {
        state='running';resume(){}
        createGain(){return {gain:{setValueAtTime(){},linearRampToValueAtTime(){}},connect(){}}}
        createOscillator(){return {frequency:{},connect(){},start(){tones++},stop(){}}}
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
 el.ack.onclick();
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
 console.log('Live monitor tests passed');
})();
