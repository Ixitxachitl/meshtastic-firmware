#pragma once

// The file browser page, served by the ESP32 web server for the SD card and by the CardputerZero's for its data folder.
// Deliberately plain: it is served from flash on a device with no room for a framework.
#ifdef ARCH_PORTDUINO
#define FILE_BROWSER_NAME "Data folder"
#define FILE_BROWSER_STORE "data folder"
#define FILE_BROWSER_MISSING "The device did not answer."
#define FILE_BROWSER_TAR "false" // files go one request each; only the ESP32 server unpacks archives
#else
#define FILE_BROWSER_NAME "SD card"
#define FILE_BROWSER_STORE "card"
#define FILE_BROWSER_MISSING "No card, or it failed to mount."
#define FILE_BROWSER_TAR "true"
#endif

static constexpr char FILE_BROWSER_PAGE[] =
    R"HTML(<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>)HTML" FILE_BROWSER_NAME R"HTML(</title><style>
:root{--bg:#faf9f7;--fg:#1c1b19;--muted:#6f6b64;--line:#e3e0da;--card:#fff;--accent:#2f6f4f;--warn:#a8442f;--chip:#efece6}
@media(prefers-color-scheme:dark){:root{--bg:#141310;--fg:#e9e7e2;--muted:#97928a;--line:#2b2925;--card:#1c1a16;--accent:#7cc4a0;--warn:#e08b74;--chip:#26241f}}
*{box-sizing:border-box}
body{margin:0;padding:24px 16px;font:14px/1.55 ui-sans-serif,system-ui,-apple-system,"Segoe UI",sans-serif;background:var(--bg);color:var(--fg)}
.wrap{max-width:720px;margin:0 auto}
h1{font-size:20px;font-weight:650;margin:0 0 2px;letter-spacing:-.01em}
.sub{color:var(--muted);font-size:13px;margin-bottom:18px}
.bar{height:6px;border-radius:99px;background:var(--chip);overflow:hidden;margin:10px 0 4px}
.bar i{display:block;height:100%;background:var(--accent);width:0;transition:width .3s}
.drop{display:block;border:1.5px dashed var(--line);border-radius:12px;padding:22px 16px;text-align:center;
 color:var(--muted);background:var(--card);cursor:pointer;transition:border-color .15s,background .15s;margin:0 0 18px}
.drop:hover,.drop.over{border-color:var(--accent);color:var(--fg)}
.drop b{color:var(--fg);font-weight:600}
.pick{margin-top:10px;border:1px solid var(--line);background:transparent;color:var(--accent);border-radius:7px;
 padding:5px 10px;font:inherit;font-size:12px;cursor:pointer}
.pick:hover{border-color:var(--accent)}
.up{display:none;margin:0 0 18px}.up.on{display:block}
.up .bar i{background:var(--accent)}
ul{list-style:none;margin:0;padding:0;border:1px solid var(--line);border-radius:12px;overflow:hidden;background:var(--card)}
li{display:flex;align-items:center;gap:12px;padding:10px 14px}
li+li{border-top:1px solid var(--line)}
.ext{flex:none;width:38px;height:38px;border-radius:9px;background:var(--chip);color:var(--muted);
 display:flex;align-items:center;justify-content:center;font:600 10px/1 ui-monospace,monospace;letter-spacing:.04em}
.ext.dir{background:transparent;border:1.5px solid var(--line);color:var(--accent);font-size:15px}
.crumb{display:flex;align-items:center;gap:4px;flex-wrap:wrap;margin:0 0 10px;font-size:13px}
.crumb button{border:0;background:none;color:var(--accent);font:inherit;cursor:pointer;padding:2px 4px;border-radius:5px}
.crumb button:hover{background:var(--chip)}
.crumb span{color:var(--muted)}
.crumb b{color:var(--fg);font-weight:600;padding:2px 4px}
li.folder .nm a{color:var(--accent)}
.msg{margin:0 0 12px;padding:9px 12px;border-radius:9px;background:var(--chip);color:var(--warn);font-size:13px;display:none}
.msg.on{display:block}
.nm{flex:1;min-width:0}
.nm a{color:inherit;text-decoration:none;font-weight:550;display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.nm a:hover{color:var(--accent);text-decoration:underline}
.sz{flex:none;color:var(--muted);font-variant-numeric:tabular-nums;font-size:13px}
.del{flex:none;border:1px solid var(--line);background:transparent;color:var(--muted);border-radius:7px;
 padding:5px 9px;font:inherit;font-size:12px;cursor:pointer}
.del:hover{border-color:var(--warn);color:var(--warn)}
li[draggable=true]{cursor:grab}
li.target,.crumb button.target{outline:2px dashed var(--accent);outline-offset:-2px}
.empty,.err{padding:26px 14px;text-align:center;color:var(--muted)}
.err{color:var(--warn)}
.foot{color:var(--muted);font-size:12px;margin-top:12px;display:flex;justify-content:space-between;gap:10px;flex-wrap:wrap}
.foot button{border:0;background:none;color:var(--accent);font:inherit;cursor:pointer;padding:0}
.view{flex:none;border:1px solid var(--line);background:transparent;color:var(--muted);border-radius:7px;
 padding:5px 9px;font:inherit;font-size:12px;cursor:pointer}
.view:hover{border-color:var(--accent);color:var(--accent)}
dialog{border:1px solid var(--line);border-radius:12px;background:var(--card);color:var(--fg);padding:0;
 width:min(680px,92vw);max-height:80vh;overflow:hidden}
dialog::backdrop{background:rgba(0,0,0,.45)}
dialog header{display:flex;align-items:center;gap:10px;padding:12px 14px;border-bottom:1px solid var(--line)}
dialog h2{font-size:14px;margin:0;flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
dialog pre{margin:0;padding:14px;overflow:auto;max-height:62vh;font:12px/1.5 ui-monospace,SFMono-Regular,Menlo,monospace;
 white-space:pre-wrap;word-break:break-word}
.note{padding:8px 14px;border-top:1px solid var(--line);color:var(--muted);font-size:12px}
#ed{width:min(900px,96vw);max-height:92vh}
#edtext{display:block;box-sizing:border-box;width:100%;height:68vh;margin:0;padding:12px 14px;border:0;resize:none;
 background:var(--card);color:var(--fg);font:12px/1.5 ui-monospace,SFMono-Regular,Menlo,monospace;tab-size:4;outline:none}
#ed header .save{border-color:var(--accent);color:var(--accent)}
</style>
<div class=wrap>
<h1>)HTML" FILE_BROWSER_NAME R"HTML(</h1>
<div class=sub id=cap>Reading the )HTML" FILE_BROWSER_STORE R"HTML(...</div>
<div class=bar><i id=capbar></i></div>

<div class=crumb id=crumb></div>
<div class=msg id=msg></div>

<label class=drop id=drop>
 <input type=file id=f multiple hidden>
 <b>Choose files</b> or drag files and folders here
 <div><button type=button class=pick id=pickdir>Upload a folder</button></div>
</label>
<input type=file id=fd webkitdirectory hidden>

<div class=up id=up><div id=upname></div><div class=bar><i id=upbar></i></div></div>

<ul id=list><li class=empty>Loading...</li></ul>
<div class=foot><span id=count></span><span><button onclick=newFile()>New file</button> &middot; <button onclick=mkdir()>New folder</button> &middot; <button onclick=load()>Refresh</button></span></div>
<div class=foot><span>Move or rename a file or folder with its Move/Rename button, or drag it onto a folder, <b>..</b> or the path above.</span></div>
<div class=foot><span>Map tiles: <b>MAP.BIN</b> at the top level, or on colour builds a style folder of PNG tiles (z/x/y.png) inside <b>/maps</b>.</span></div>
</div>
<dialog id=dlg><header><h2 id=dlgname></h2><button class=view onclick="dlg.close()">Close</button></header>
<pre id=dlgbody></pre><div class=note id=dlgnote></div></dialog>
<dialog id=ed><header><h2 id=edname></h2><button class="view save" id=edsave onclick=edSave()>Save</button>
<button class=view onclick=edClose()>Close</button></header>
<textarea id=edtext spellcheck=false></textarea><div class=note id=ednote></div></dialog>
<script>
var L=document.getElementById('list'),cwd='/';
function sz(n){n=+n||0;return n>=1073741824?(n/1073741824).toFixed(2)+' GB':n>=1048576?(n/1048576).toFixed(1)+' MB':n>=1024?(n/1024).toFixed(1)+' kB':n+' B'}
function ext(n){var i=n.lastIndexOf('.');return i>0&&i<n.length-1?n.slice(i+1).slice(0,4).toUpperCase():'\u2022'}
function join(d,n){return d==='/'?'/'+n:d+'/'+n}
function say(t){var m=document.getElementById('msg');m.textContent=t||'';m.className=t?'msg on':'msg'}
function go(d){cwd=d||'/';load()}
function crumbs(){
 var c=document.getElementById('crumb');c.innerHTML='';
 var parts=cwd.split('/').filter(Boolean),path='/';
 var b=document.createElement('button');b.textContent=')HTML" FILE_BROWSER_NAME
    R"HTML(';b.onclick=function(){go('/')};dropTarget(b,'/');c.appendChild(b);
 parts.forEach(function(seg,i){
  var sp=document.createElement('span');sp.textContent='/';c.appendChild(sp);
  path=join(path,seg);
  if(i===parts.length-1){var cur=document.createElement('b');cur.textContent=seg;c.appendChild(cur)}
  else{var t=path,x=document.createElement('button');x.textContent=seg;x.onclick=function(){go(t)};dropTarget(x,t);c.appendChild(x)}})}
function del(f){
 var full=join(cwd,f.name);
 var q=f.dir?'Delete the folder '+full+' and everything inside it?':'Delete '+full+' from the )HTML" FILE_BROWSER_STORE R"HTML(?';
 if(busy){say('Wait for the current upload or delete to finish.');return}
 if(!confirm(q))return;
 say('');busy=true;
 var up=document.getElementById('up'),nm=document.getElementById('upname'),removed=0,idle=0;
 document.getElementById('upbar').style.width='0';
 function end(msg){busy=false;up.className='up';say(msg);load()}
 // The device deletes for a moment per request and answers "partial" until the folder is gone.
 (function again(){
  fetch('/json/fs/delete/sd?delete='+encodeURIComponent(full),{method:'DELETE'})
   .then(function(r){return r.json()}).then(function(j){
    removed+=+j.removed||0;
    idle=+j.removed?0:idle+1;
    if(j.status==='partial'&&idle>=10){end('Delete of '+f.name+' is making no progress; stopped after '+removed+' items.');return}
    if(j.status==='partial'){up.className='up on';nm.textContent='Deleting '+full+' - '+removed+' items removed';again();return}
    end(j.status==='ok'?'':'Could not delete '+f.name+(j.error?': '+j.error:''))})
   .catch(function(){end('Could not delete '+f.name+' - the request failed')})})()}
function mkdir(){
 if(busy){say('Wait for the current upload or delete to finish.');return}
 var n=prompt('New folder in '+cwd);
 if(n===null)return;
 n=n.trim();
 if(!n||/[\/\\]/.test(n)||/^\.+$/.test(n)){say('A folder name cannot be empty, dots only, or contain slashes.');return}
 say('');
 fetch('/json/fs/mkdir/sd?path='+encodeURIComponent(join(cwd,n)),{method:'POST'})
  .then(function(r){return r.json()}).then(function(j){
   if(j.status!=='ok')say('Could not create '+n+(j.error?': '+j.error:''));load()})
  .catch(function(){say('Could not create '+n+' - the request failed');load()})}
// A card rename: instant for a file or a whole folder. A destination that is a folder receives it under its own name.
var MOVE_TYPE='text/x-sd-path';
function move(from,to){
 if(busy){say('Wait for the current upload or delete to finish.');return}
 say('');
 fetch('/json/fs/move/sd?from='+encodeURIComponent(from)+'&to='+encodeURIComponent(to),{method:'POST'})
  .then(function(r){return r.json()}).then(function(j){
   if(j.status!=='ok')say('Could not move '+from+(j.error?': '+j.error:''));load()})
  .catch(function(){say('Could not move '+from+' - the request failed');load()})}
function moveAsk(f){
 var full=join(cwd,f.name);
 var to=prompt('Move or rename '+full+'\nNew path, or a folder to move it into:',full);
 if(to===null)return;
 to=to.trim();
 if(!to||to===full)return;
 if(to[0]!=='/')to=join(cwd,to);
 move(full,to)}
function dropTarget(el,dir){
 function ours(e){return Array.prototype.indexOf.call(e.dataTransfer.types,MOVE_TYPE)>=0}
 el.addEventListener('dragover',function(e){if(ours(e)){e.preventDefault();e.dataTransfer.dropEffect='move';el.classList.add('target')}});
 el.addEventListener('dragleave',function(){el.classList.remove('target')});
 el.addEventListener('drop',function(e){
  el.classList.remove('target');
  if(!ours(e))return;
  e.preventDefault();e.stopPropagation();
  var from=e.dataTransfer.getData(MOVE_TYPE);
  if(from&&from!==dir)move(from,dir)})}
// Read with fetch, never as a navigation: the bytes stay in the page, so nothing reaches the
// downloads folder and the browser never has to decide whether the file type is dangerous.
function view(f){
 var dlg=document.getElementById('dlg'),full=join(cwd,f.name);
 document.getElementById('dlgname').textContent=full;
 document.getElementById('dlgbody').textContent='Reading...';
 document.getElementById('dlgnote').textContent='';
 dlg.showModal();
 var shown=0;
 // Taken from the response rather than assumed: the cap lives in the firmware, so this cannot drift.
 fetch('/sd/?preview=1&p='+encodeURIComponent(full)).then(function(r){
  shown=+r.headers.get('Content-Length')||0;return r.text()}).then(function(t){
  // Control bytes would wreck the layout, so show them as dots. Printable UTF-8 is left alone.
  document.getElementById('dlgbody').textContent=t.replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g,'\u00b7')||'(empty file)';
  document.getElementById('dlgnote').textContent=shown<f.size?'First '+sz(shown)+' of '+sz(f.size)+' - preview only':sz(f.size)+' - whole file';
 }).catch(function(){document.getElementById('dlgbody').textContent='Could not read the file.'})}
// A plain text editor. The whole file is read into the page, and saved back as one upload slice at offset 0,
// which the device takes as "replace this file" - the same path a re-upload takes.
var EDIT_MAX=262144,edPath='',edOriginal='',edCrlf=false;
function edNote(t){document.getElementById('ednote').textContent=t||''}
function edDirty(){return document.getElementById('edtext').value!==edOriginal}
function edOpen(full,text){
 edPath=full;edCrlf=/\r\n/.test(text);
 edOriginal=text.replace(/\r\n/g,'\n');
 var ta=document.getElementById('edtext');ta.value=edOriginal;
 document.getElementById('edname').textContent=full;
 edNote(edCrlf?'Windows line endings are kept':'');
 document.getElementById('ed').showModal();ta.focus()}
function edit(f){
 var full=join(cwd,f.name);
 if(f.size>EDIT_MAX){say(f.name+' is too large to edit here ('+sz(f.size)+'; up to '+sz(EDIT_MAX)+').');return}
 say('');
 fetch('/sd/?p='+encodeURIComponent(full)).then(function(r){if(!r.ok)throw 0;return r.text()}).then(function(t){
  if(t.indexOf('\u0000')>=0){say(f.name+' looks like a binary file, not text.');return}
  edOpen(full,t)}).catch(function(){say('Could not read '+f.name+'.')})}
function newFile(){
 if(busy){say('Wait for the current upload or delete to finish.');return}
 var n=prompt('New file in '+cwd);
 if(n===null)return;
 n=n.trim();
 if(!n||/[\/\\]/.test(n)||/^\.+$/.test(n)){say('A file name cannot be empty, dots only, or contain slashes.');return}
 edOpen(join(cwd,n),'')}
function edSave(){
 if(busy){edNote('Wait for the current upload or delete to finish.');return}
 var text=document.getElementById('edtext').value,body=edCrlf?text.replace(/\n/g,'\r\n'):text;
 var blob=new Blob([body],{type:'text/plain'});
 if(blob.size>CHUNK){edNote('Too large to save in one go ('+sz(blob.size)+').');return}
 var slash=edPath.lastIndexOf('/'),dir=edPath.slice(0,slash)||'/',name=edPath.slice(slash+1);
 var btn=document.getElementById('edsave');btn.disabled=true;edNote('Saving...');
 post('/upload/sd?path='+encodeURIComponent(dir)+'&name='+encodeURIComponent(name)+'&offset=0',blob).then(function(){
  edOriginal=text;edNote('Saved '+sz(blob.size));btn.disabled=false;load()})
  .catch(function(e){edNote('Could not save: '+e.message);btn.disabled=false})}
function edClose(){
 if(edDirty()&&!confirm('Close without saving your changes?'))return;
 document.getElementById('ed').close()}
document.getElementById('ed').addEventListener('cancel',function(e){if(edDirty()&&!confirm('Close without saving your changes?'))e.preventDefault()});
document.getElementById('edtext').addEventListener('keydown',function(e){
 if((e.ctrlKey||e.metaKey)&&e.key==='s'){e.preventDefault();edSave();return}
 if(e.key==='Tab'){e.preventDefault();var t=e.target,a=t.selectionStart;t.setRangeText('\t',a,t.selectionEnd,'end')}});
function upRow(){
 var li=document.createElement('li');li.className='folder';
 var e=document.createElement('div');e.className='ext dir';e.textContent='\u2191';
 var d=document.createElement('div');d.className='nm';
 var a=document.createElement('a');a.href='#';a.textContent='..';
 var parent=cwd.slice(0,cwd.lastIndexOf('/'))||'/';
 a.onclick=function(ev){ev.preventDefault();go(parent)};
 dropTarget(li,parent);
 d.appendChild(a);li.append(e,d);return li}
function row(f){
 var li=document.createElement('li');
 var e=document.createElement('div');e.className=f.dir?'ext dir':'ext';e.textContent=f.dir?'\u25b8':ext(f.name);
 var d=document.createElement('div');d.className='nm';
 var a=document.createElement('a');a.textContent=f.name;
 var full=join(cwd,f.name);
 if(f.dir){li.className='folder';a.href='#';a.onclick=function(ev){ev.preventDefault();go(full)}}
 else{a.href='/sd/?p='+encodeURIComponent(full);a.download=f.name}
 d.appendChild(a);
 var s=document.createElement('div');s.className='sz';s.textContent=f.dir?'':sz(f.size);
 li.append(e,d,s);
 if(!f.dir){var v=document.createElement('button');v.className='view';v.textContent='View';v.onclick=function(){view(f)};li.append(v)}
 if(!f.dir&&f.size<=EDIT_MAX){var ed=document.createElement('button');ed.className='view';ed.textContent='Edit';ed.onclick=function(){edit(f)};li.append(ed)}
 var m=document.createElement('button');m.className='view';m.textContent='Move/Rename';m.onclick=function(){moveAsk(f)};li.append(m);
 var b=document.createElement('button');b.className='del';b.textContent='Delete';b.onclick=function(){del(f)};
 li.append(b);
 // Drag a row onto a folder row, the up row or a path segment to move it there.
 li.draggable=true;
 li.addEventListener('dragstart',function(ev){ev.dataTransfer.setData(MOVE_TYPE,full);ev.dataTransfer.effectAllowed='move'});
 if(f.dir)dropTarget(li,full);
 return li}
function load(){
 crumbs();
 fetch('/json/fs/browse/sd?path='+encodeURIComponent(cwd)).then(function(r){return r.json()}).then(function(j){
  var all=(j.data&&j.data.files||[]).filter(function(f){return f&&f.name});
  // Folders first, then files, each alphabetically - the order the card hands them back is arbitrary.
  all.sort(function(a,b){return (b.dir?1:0)-(a.dir?1:0)||a.name.localeCompare(b.name)});
  L.innerHTML='';
  if(cwd!=='/')L.appendChild(upRow());
  if(!all.length&&cwd==='/')L.innerHTML='<li class=empty>The )HTML" FILE_BROWSER_STORE R"HTML( is empty.</li>';
  else if(!all.length)L.appendChild(Object.assign(document.createElement('li'),{className:'empty',textContent:'This folder is empty.'}));
  all.forEach(function(f){L.appendChild(row(f))});
  var fs=j.data&&j.data.filesystem||{},t=+fs.total||0,u=+fs.used||0;
  document.getElementById('cap').textContent=t?sz(u)+' used of '+sz(t)+' \u2022 '+sz(t-u)+' free':'Capacity unknown';
  document.getElementById('capbar').style.width=t?Math.min(100,u/t*100)+'%':'0';
  var nf=all.filter(function(f){return !f.dir}).length,nd=all.length-nf;
  document.getElementById('count').textContent=nf+(nf===1?' file':' files')+(nd?', '+nd+(nd===1?' folder':' folders'):'');
 }).catch(function(e){L.innerHTML='<li class=err>Could not read the )HTML" FILE_BROWSER_STORE R"HTML(.</li>';
  document.getElementById('cap').textContent=')HTML" FILE_BROWSER_MISSING R"HTML('})}
var drop=document.getElementById('drop'),inp=document.getElementById('f'),dirInp=document.getElementById('fd');
;['dragenter','dragover'].forEach(function(t){drop.addEventListener(t,function(e){e.preventDefault();drop.classList.add('over')})});
;['dragleave','drop'].forEach(function(t){drop.addEventListener(t,function(e){e.preventDefault();drop.classList.remove('over')})});
function flat(lists){return [].concat.apply([],lists)}
function named(files,rel){return Array.prototype.map.call(files,function(f){return{file:f,path:rel&&f.webkitRelativePath||f.name}})}
// A dropped folder is walked through its entries; readEntries hands them back in batches, ending with an empty one.
function walk(en){
 if(en.isFile)return new Promise(function(res,rej){en.file(function(f){res([{file:f,path:en.fullPath.replace(/^\/+/,'')}])},rej)});
 return new Promise(function(res,rej){
  var rd=en.createReader(),kids=[];
  (function more(){rd.readEntries(function(batch){
   if(!batch.length){Promise.all(kids.map(walk)).then(function(l){res(flat(l))},rej);return}
   kids.push.apply(kids,batch);more()},rej)})()})}
drop.addEventListener('drop',function(e){
 // Entries are only readable during the event itself, so take them all before going async.
 var items=e.dataTransfer.items,entries=[];
 for(var i=0;items&&i<items.length;i++){var en=items[i].webkitGetAsEntry&&items[i].webkitGetAsEntry();if(en)entries.push(en)}
 if(!entries.length){queue(named(e.dataTransfer.files),false);return}
 var folder=entries.some(function(en){return en.isDirectory});
 say('Reading what was dropped...');
 Promise.all(entries.map(walk)).then(function(l){say('');queue(flat(l),folder)})
  .catch(function(){say('Could not read what was dropped.')})});
inp.addEventListener('change',function(){queue(named(inp.files),false);inp.value=''});
dirInp.addEventListener('change',function(){queue(named(dirInp.files,true),true);dirInp.value=''});
document.getElementById('pickdir').addEventListener('click',function(e){e.preventDefault();e.stopPropagation();dirInp.click()});
// One HTTP request per slice. A slice that fails is retried on its own, and the device reports
// how much it actually has, so a retry resumes from there instead of restarting a 474MB transfer.
var CHUNK=1048576,TRIES=4,busy=false;
var JUNK=/(^|\/)(\.DS_Store|Thumbs\.db|desktop\.ini)$/i;
function post(url,body){
 return new Promise(function(res,rej){
  var x=new XMLHttpRequest();
  x.open('POST',url);
  x.setRequestHeader('Content-Type','application/octet-stream');
  x.onload=function(){
   var j={};try{j=JSON.parse(x.responseText||'{}')}catch(e){}
   if(x.status<400&&j.status==='ok')res({have:j.size,skipped:!!j.skipped,j:j});
   // 409 carries the device's actual length: resume from there rather than failing outright.
   else if(x.status===409&&typeof j.have==='number')res({have:j.have,j:j});
   else rej(new Error(j.error||('HTTP '+x.status)));
  };
  x.onerror=function(){rej(new Error('connection lost'))};
  x.send(body);
 })}
function put(it,base,off,skip){
 var end=Math.min(off+CHUNK,it.file.size);
 return post('/upload/sd?path='+encodeURIComponent(base)+'&name='+encodeURIComponent(it.path)+'&offset='+off+
  (skip?'&skipsame='+it.file.size:''),it.file.slice(off,end))}
// Several files go as one tar stream the device unpacks as it arrives: one request per slice, not per file.
// The Blob only references the files, so nothing is read into memory up front.
var enc=new TextEncoder();
function tarHeader(name,size,type){
 var h=new Uint8Array(512);
 function field(s,at,len){h.set(enc.encode(s).subarray(0,len),at)}
 function oct(n,len){return n.toString(8).padStart(len-1,'0')}
 field(name,0,100);field('0000644',100,8);field('0000000',108,8);field('0000000',116,8);
 field(oct(size,12),124,12);field(oct(Math.floor(Date.now()/1000),12),136,12);
 h.fill(32,148,156);h[156]=type.charCodeAt(0);field('ustar',257,6);field('00',263,2);
 var sum=0;for(var k=0;k<512;k++)sum+=h[k];
 field(oct(sum,7),148,6);h[154]=0;h[155]=32;
 return h}
function tarParts(items){
 var parts=[],starts=[],pos=0;
 function add(p){parts.push(p);pos+=p.size!==undefined?p.size:p.length}
 items.forEach(function(it){
  starts.push(pos);
  var name=enc.encode(it.path);
  // Past ustar's 100 bytes, a GNU long-name entry carries the path.
  if(name.length>100){var ln=new Uint8Array(Math.ceil((name.length+1)/512)*512);ln.set(name);
   add(tarHeader('././@LongLink',name.length+1,'L'));add(ln)}
  add(tarHeader(it.path,it.file.size,'0'));add(it.file);
  var pad=(512-it.file.size%512)%512;if(pad)add(new Uint8Array(pad))});
 add(new Uint8Array(1024));
 return {blob:new Blob(parts),starts:starts,size:pos}}
// Resolves once the whole file is on the card. An empty file still takes one request, to create it.
function sendOne(it,base,skip,show){
 return new Promise(function(res,rej){
  var off=0,sent=false;
  function step(){
   if(sent&&off>=it.file.size){res(false);return}
   var attempt=0;
   (function tryOnce(){
    show(it,off,attempt);
    put(it,base,off,skip&&off===0).then(function(r){
     if(r.skipped){res(true);return}
     sent=true;off=r.have;step()})
     .catch(function(e){
      if(++attempt>=TRIES){rej(e);return}
      setTimeout(tryOnce,1000*attempt); // back off a little, the card may just be busy
     })})()}
  step()})}
function queue(items,folder){
 items=items.filter(function(it){return it.file&&!JUNK.test(it.path)});
 if(!items.length)return;
 if(busy){say('Wait for the current upload to finish.');return}
 busy=true;
 items.sort(function(a,b){return a.path<b.path?-1:a.path>b.path?1:0});
 var up=document.getElementById('up'),bar=document.getElementById('upbar'),nm=document.getElementById('upname');
 up.className='up on';bar.style.width='0';say('');
 var base=cwd,many=items.length>1,i=0,done=0,skipped=0,started=Date.now();
 var total=items.reduce(function(s,it){return s+it.file.size},0);
 function show(it,off,attempt){
  var sent=done+off,secs=(Date.now()-started)/1000,rate=sent/Math.max(secs,1);
  var left=rate>0?Math.round((total-sent)/rate):0;
  nm.textContent='Uploading '+(many?(i+1)+' of '+items.length+': ':'')+it.path+' - '+sz(sent)+' of '+sz(total)+
   (rate>0?'  ('+sz(rate)+'/s, '+Math.floor(left/60)+'m '+(left%60)+'s left)':'')+
   (skipped?'  • '+skipped+' already there, skipped':'')+
   (attempt?'  retry '+attempt+'/'+TRIES:'');
  bar.style.width=(total?sent/total*100:i/items.length*100)+'%'}
 function finish(){
  busy=false;bar.style.width='100%';
  nm.textContent='Uploaded '+(many?items.length+' files'+(skipped?' ('+skipped+' already there)':''):items[0].path);
  setTimeout(function(){up.className='up';load()},900)}
 function fail(e){
  busy=false;nm.textContent='Upload failed';
  say('Stopped at '+items[i].path+(many?' ('+i+' of '+items.length+' done)':'')+': '+e.message+
   (folder?'. Upload the same folder again to resume; files already there are skipped.':'. Pick the same file again to retry.'));
  setTimeout(function(){up.className='up';load()},1500)}
 function next(){
  if(i>=items.length){finish();return}
  var it=items[i];
  sendOne(it,base,folder,show).then(function(wasSkipped){done+=it.file.size;if(wasSkipped)skipped++;i++;next()}).catch(fail)}
 function sendTar(){
  var t,id,off,from,skippedBefore=0;
  // An archive of items[k..]. A device restart forgets the archive, so the page starts a fresh one at the
  // file it was on: every file before that one had been fully written and closed.
  function begin(k){
   from=i=k;skippedBefore=skipped;t=tarParts(items.slice(k));off=0;total=t.size;
   id=Date.now().toString(36)+Math.random().toString(36).slice(2,8)}
  begin(0);
  function step(){
   if(off>=t.size){finish();return}
   while(i+1-from<t.starts.length&&t.starts[i+1-from]<=off)i++;
   var attempt=0;
   (function tryOnce(){
    show(items[i],off,attempt);
    post('/upload/sd?path='+encodeURIComponent(base)+'&tar='+id+'&offset='+off+(folder?'&skipsame=1':''),
     t.blob.slice(off,Math.min(off+CHUNK,t.size)))
     .then(function(r){
      if(r.j.status==='ok')skipped=skippedBefore+(+r.j.skipped||0);
      if(r.j.status!=='ok'&&r.have===0&&off>0){begin(i);step();return}
      off=r.have;step()})
     .catch(function(e){
      if(++attempt>=TRIES){fail(e);return}
      setTimeout(tryOnce,1000*attempt)})})()}
  step()}
 if(many&&)HTML" FILE_BROWSER_TAR R"HTML()sendTar();else next()}
load();
</script>)HTML";
