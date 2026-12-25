// Preview only. Neither the QR code nor the input forms contact a vehicle.
// Only the last six characters are kept, in memory, after a simulated success.
let settingsPage='',linkedTail='',settingsTimer=0,scanExpires=0;
let pendingVin='',fromPhone=false,vinTab=1,pairStarted=0;
const phone=$('phone'),manual=$('manualVin'),phoneInput=$('phoneVin');
function clearVin(){
  pendingVin='';fromPhone=false;
  manual.value=phoneInput.value=$('fullVin').textContent=$('tail').textContent='';
}
function clearPage(){
  clearTimeout(settingsTimer);settingsTimer=0;
  if(phone.open)phone.close();
  phoneInput.value='';
}
function leaveSettings(){
  clearPage();clearVin();
  settingsPage='';
  $('linkedVin').textContent=$('pairDone').textContent='';
}
function showPage(page){
  clearPage();
  settingsPage=page;
  if(page==='menu'){
    clearVin();
    $('demoMode').querySelector('span').textContent=demo?'退出演示':'演示模式';
  }else if(page==='scan'){
    clearVin();
    scanExpires=performance.now()+phoneWindowMs;
    scanTick();
  }else if(page==='manual'){
    manual.value=pendingVin;fromPhone=false;
    vinTab=1;showKeys();
  }else if(page==='confirm'){
    $('tail').textContent=pendingVin.slice(-6);
    $('fullVin').textContent=pendingVin;
    $('editVin').textContent=fromPhone?'重新扫码':'修改车架号';
  }else if(page==='linked'){
    $('linkedVin').textContent='模拟配对  ·  VIN  ••• '+linkedTail;
  }
  // Menus and the pairing code stay upright, including when HUD is enabled.
  toggleEditor(false);
}
function closeSettings(){
  leaveSettings();toggleEditor(false);
}
function power(){
  if(settingsPage)closeSettings();
  else showPage('menu');
}
function previousPage(){
  if(settingsPage==='menu'||settingsPage==='done')closeSettings();
  else if(settingsPage==='manual')showPage('scan');
  else if(settingsPage==='confirm')editVin();
  else if(settingsPage==='forget')showPage('linked');
  else showPage('menu');
}
for(const id of ['power','powerKey'])$(id).onclick=power;
for(const b of document.querySelectorAll('#settings [data-action]')){
  b.onclick=()=>b.dataset.action==='close'?closeSettings():showPage(b.dataset.action);
}
$('demoMode').onclick=()=>{
  if(demo)endDemo();else beginDemo();
  closeSettings();
};
$('pairVehicle').onclick=()=>showPage(linkedTail?'linked':'scan');
$('newCode').onclick=()=>showPage('scan');
$('byHand').onclick=()=>showPage('manual');
function scanTick(){
  clearTimeout(settingsTimer);
  const now=performance.now(),seconds=secondsLeft(scanExpires,now);
  if(!seconds){showPage('expired');return false}
  const remaining=seconds+' s';
  $('scanHint').textContent=(phone.open?'手机已连接':'点二维码模拟扫码')+'  ·  '+remaining;
  $('phoneTimer').textContent=remaining;
  settingsTimer=setTimeout(scanTick,Math.ceil(scanExpires-now-(seconds-1)*1000));
  return true;
}
$('scanCode').onclick=()=>{
  if(!scanTick())return;
  phone.showModal();readPhone();scanTick();
};
$('cancelPhone').onclick=()=>phone.close();
phone.onclose=()=>{
  phoneInput.value='';
  if(settingsPage==='scan')scanTick();
};
function normalizeInput(input){
  const text=cleanVin(input.value);
  if(text!==input.value){
    const cursor=cleanVin(input.value.slice(0,input.selectionStart)).length;
    input.value=text;input.setSelectionRange(cursor,cursor);
  }
  return text;
}
function readPhone(){
  const value=normalizeInput(phoneInput),valid=validVin(value);
  $('sendVin').disabled=!valid;
  $('phoneHint').textContent=valid?'17 / 17　格式正确':
    /[^A-HJ-NPR-Z0-9]/.test(value)?'仅限数字和字母，排除 I、O、Q':
    value.length>17?'超过 17 位，请检查':value.length+' / 17';
}
phoneInput.oninput=readPhone;
$('exampleVin').onclick=()=>{phoneInput.value=sampleVin;readPhone()};
$('phoneForm').onsubmit=e=>{
  e.preventDefault();
  if(settingsPage!=='scan'||!phone.open||!scanTick())return;
  confirmVin(phoneInput.value,true);
};
function showKeys(){
  for(const [index,tab] of Array.from($('keysTabs').children).entries()){
    tab.setAttribute('aria-pressed',index===vinTab);
    tab.onclick=()=>{vinTab=index;showKeys()};
  }
  $('vinKeys').replaceChildren();
  for(const c of vinKeys[vinTab]){
    const key=document.createElement('button');
    key.textContent=c;
    key.onclick=()=>{
      if(manual.value.length<17){manual.value+=c;readManual()}
    };
    $('vinKeys').append(key);
  }
  for(const index of (vinTab===0?[1,2]:vinTab===2?[0]:[])){
    const shortcut=document.createElement('button');
    shortcut.className='shortcut';shortcut.textContent=$('keysTabs').children[index].textContent;
    shortcut.onclick=()=>{vinTab=index;showKeys()};
    $('vinKeys').append(shortcut);
  }
  readManual();
}
function readManual(){
  const value=normalizeInput(manual),invalid=/[^A-HJ-NPR-Z0-9]/.test(value);
  $('vinCount').textContent=invalid?'请检查字符':value.length>17?'超过 17 位':'VIN  '+value.length+' / 17';
  $('nextVin').disabled=!validVin(value);
  $('eraseVin').disabled=!value;
  for(const key of $('vinKeys').children){
    if(!key.classList.contains('shortcut'))key.disabled=value.length>=17;
  }
}
manual.oninput=readManual;
manual.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();$('nextVin').click()}};
$('manualExample').onclick=()=>{manual.value=sampleVin;readManual()};
$('eraseVin').onclick=()=>{manual.value=manual.value.slice(0,-1);readManual()};
$('nextVin').onclick=()=>confirmVin(manual.value,false);
function confirmVin(value,phoneSource){
  if(!validVin(value))return;
  pendingVin=value;fromPhone=phoneSource;
  showPage('confirm');
}
function editVin(){showPage(fromPhone?'scan':'manual')}
$('editVin').onclick=editVin;
$('sendPair').onclick=()=>{
  if(settingsPage!=='confirm'||!validVin(pendingVin))return;
  pairStarted=performance.now();
  showPage('progress');pairTick();
};
function progress(stage,title,text){
  $('pairIcon').hidden=stage==='timeout';
  $('pairIcon').classList.toggle('card',stage==='card');
  $('swipeCard').hidden=stage!=='card';
  $('pairRetry').hidden=stage!=='timeout';
  $('stopPair').textContent=stage==='timeout'?'返回设置':'停止连接';
  if($('pairTitle').textContent!==title)$('pairTitle').textContent=title;
  $('pairHint').textContent=text;
}
function pairTick(){
  clearTimeout(settingsTimer);
  const elapsed=performance.now()-pairStarted;
  const stage=pairingStage(elapsed);
  if(stage==='timeout'){
    progress(stage,'刷卡超时','未收到确认，请重新核对车架号');
  }else if(stage==='card'){
    const deadline=cardStartMs+cardWindowMs,seconds=secondsLeft(deadline,elapsed);
    progress(stage,'等待钥匙卡确认','将钥匙卡放在车内读卡区\n按车机提示确认添加  ·  '+seconds+' s');
    settingsTimer=setTimeout(pairTick,Math.ceil(deadline-elapsed-(seconds-1)*1000));
  }else{
    progress(stage,stage==='search'?'正在搜索车辆':'正在连接车辆','请保持车辆唤醒\nVIN  ••• '+pendingVin.slice(-6));
    settingsTimer=setTimeout(pairTick,Math.ceil((stage==='search'?searchMs:cardStartMs)-elapsed));
  }
}
$('pairRetry').onclick=()=>showPage('confirm');
function simulateVerification(tail){
  showPage('progress');
  progress('verify','正在验证','正在读取模拟车辆数据');
  settingsTimer=setTimeout(()=>{
    linkedTail=tail;
    endDemo();state.gear='P';
    clearVin();
    $('pairDone').textContent='VIN  ••• '+linkedTail+'\n已收到模拟车辆数据';
    showPage('done');
  },verifyMs);
}
$('swipeCard').onclick=()=>{
  if(settingsPage!=='progress'||!validVin(pendingVin))return;
  if(pairingStage(performance.now()-pairStarted)!=='card'){pairTick();return}
  simulateVerification(pendingVin.slice(-6));
};
$('reconnect').onclick=()=>{if(linkedTail)simulateVerification(linkedTail)};
$('forget').onclick=()=>showPage('forget');
$('confirmForget').onclick=()=>{
  linkedTail='';$('linkedVin').textContent=$('pairDone').textContent='';
  endDemo();state.gear=null;
  showPage('menu');
  message('已解除模拟绑定');
};
