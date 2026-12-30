// Exercise the page's handlers without a browser or any network calls.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const html = require('node:fs').readFileSync('web/index.html','utf8');
const source = html.split('<script>')[1].split('</script>')[0];
function panel(hostname, fetch) {
    function element() {
        return {
            classList:{toggle(){}}, value:'', children:[],
            appendChild(e){this.children.push(e);return e},
            append(){}, prepend(){}, focus(){}
        };
    }
    const el = Object.fromEntries([...html.matchAll(/ id="([^"]+)"/g)].map(m=>[m[1],element()]));
    const document = {getElementById:id=>el[id], body:element(),createElement:element,addEventListener(){}};
    const context=vm.createContext({document,location:{hostname},fetch,AbortController,
        setTimeout(){},clearTimeout(){},setInterval(){}});
    vm.runInContext(source,context);
    el.typeCode = value=>{el.pin.value=value;el.pin.oninput()};
    el.send = ()=>el.form.onsubmit({preventDefault(){}});
    return el;
}
(async()=>{
    const d=panel('');
    assert.equal(d.title.textContent,'System armed');
    d.trigger.onclick();
    assert.equal(d.alert.hidden,false);
    assert.equal(d.submit.textContent,'Turn off alarm');
    d.typeCode('12abc');
    assert.equal(d.submit.disabled,true);
    d.typeCode('999999');
    await d.send();
    assert.match(d.message.textContent,/Incorrect/);
    assert.equal(d.alert.hidden,false);
    d.typeCode('123456');
    assert.equal(d.boxes.children[0].textContent,'●');
    await d.send();
    assert.equal(d.alert.hidden,true);
    assert.equal(d.title.textContent,'System armed');
    d.toggle.onclick();
    assert.equal(d.alert.hidden,false);
    d.typeCode('123456');
    assert.equal(d.submit.disabled,true);
    d.toggle.onclick();
    await d.send();
    d.typeCode('123456');
    await d.send();
    d.toggle.onclick();
    assert.equal(d.alert.hidden,true);
    d.toggle.onclick();
    d.toggle.onclick();
    d.toggle.onclick();
    for(let i=0;i<3;i++){d.typeCode('999999');await d.send()}
    assert.match(d.submit.textContent,/Locked/);
    const calls=[];
    const live=panel('192.168.4.1',async(path,opts)=>{
        calls.push([path,opts.body]);
        if(path==='/action')throw Error('offline');
        return {ok:true,json:async()=>({alarm:1,door:0,lock:0,grant:0})};
    });
    await new Promise(resolve=>setImmediate(resolve));
    assert.equal(live.demo.hidden,true);
    live.typeCode('001234');
    await live.send();
    assert.deepEqual(calls,[['/state',undefined],['/action','R001234']]);
    assert.equal(live.alert.hidden,false);
    assert.equal(live.pin.value,'');
    assert.equal(live.submit.disabled,true);
    assert.match(live.message.textContent,/No confirmation/);
    console.log('Panel logic checks passed');
})();
