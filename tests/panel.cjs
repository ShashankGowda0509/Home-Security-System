// Exercise the page's handlers without a browser or any network calls.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const html = require('node:fs').readFileSync('web/index.html','utf8');
const source = html.split('<script>')[1].split('</script>')[0];
function panel(fetch, protocol='http:') {
    function element() {
        return {
            classList:{toggle(){}}, value:'', children:[],
            appendChild(e){this.children.push(e);return e},
            append(){}, prepend(){}, focus(){}
        };
    }
    const el = Object.fromEntries([...html.matchAll(/ id="([^"]+)"/g)].map(m=>[m[1],element()]));
    const document = {getElementById:id=>el[id], body:element(),createElement:element,addEventListener(){}};
    const context=vm.createContext({document,location:{protocol},fetch,AbortController,
        setTimeout(){},clearTimeout(){},setInterval(){}});
    vm.runInContext(source,context);
    el.typeCode = value=>{el.pin.value=value;el.pin.oninput()};
    el.send = ()=>el.form.onsubmit({preventDefault(){}});
    return el;
}
(async()=>{
    const file=panel(undefined,'file:');
    file.typeCode('001234');
    assert.equal(file.submit.disabled,true);
    assert.equal(file.link.textContent,'Hub offline');
    const replies=[
        {alarm:1,door:0,lock:0,grant:0},
        {alarm:1,door:0,lock:0,grant:0,result:'denied'},
        {alarm:0,door:0,lock:0,grant:0,result:'reset'},
        {alarm:0,door:0,lock:0,grant:30,result:'granted'},
        {alarm:0,door:0,lock:60,grant:0,result:'locked'}
    ];
    const sent=[];
    const d=panel(async(path,opts)=>{
        sent.push([path,opts.body]);
        return {ok:true,json:async()=>replies.shift()};
    });
    await new Promise(resolve=>setImmediate(resolve));
    assert.equal(d.alert.hidden,false);
    assert.equal(d.submit.textContent,'Turn off alarm');
    d.typeCode('12abc');
    assert.equal(d.submit.disabled,true);
    d.typeCode('999999');
    await d.send();
    assert.match(d.message.textContent,/Incorrect/);
    assert.equal(d.alert.hidden,false);
    d.typeCode('001234');
    assert.equal(d.boxes.children[0].textContent,'●');
    await d.send();
    assert.equal(d.alert.hidden,true);
    assert.equal(d.title.textContent,'System armed');
    d.typeCode('001234');
    await d.send();
    assert.match(d.title.textContent,/Entry allowed/);
    assert.deepEqual(sent.at(-1),['/action','E001234']);
    d.typeCode('999999');
    await d.send();
    assert.match(d.submit.textContent,/Locked/);
    assert.equal(d.submit.disabled,true);
    for(const data of [{},{alarm:1,door:1,lock:0,grant:0},{alarm:1,door:-1,lock:0,grant:0}]){
        const blocked=panel(async()=>({ok:true,json:async()=>data}));
        await new Promise(resolve=>setImmediate(resolve));
        blocked.typeCode('001234');
        assert.equal(blocked.submit.disabled,true);
    }
    const calls=[];
    const live=panel(async(path,opts)=>{
        calls.push([path,opts.body]);
        if(path==='/action')throw Error('offline');
        return {ok:true,json:async()=>({alarm:1,door:0,lock:0,grant:0})};
    });
    await new Promise(resolve=>setImmediate(resolve));
    live.typeCode('001234');
    await live.send();
    assert.deepEqual(calls,[['/state',undefined],['/action','R001234']]);
    assert.equal(live.alert.hidden,false);
    assert.equal(live.pin.value,'');
    assert.equal(live.submit.disabled,true);
    assert.match(live.message.textContent,/No confirmation/);
    console.log('Panel logic checks passed');
})();
