/* Browser-only model of the VISUALS layout in src/menu/root_menu.cpp.
   No values are sent to or read from the game. */
const state = {
  section: 'Visuals', tab: 'Enemy', visualsTab: 'Enemy', miscTab: 'Main',
  data: {Enemy: {Enable: true}, Teammate: {Enable: true}, Local: {}, Weapon: {"Weapon enable": true}, World: {}, Misc: {"Auto-accept matchmaking": true}},
  colors: {}, selects: {}, multiselects: {'Misc:multi:Options':['View angles'], 'Local:multi:Weapon viewmodel in':['First person','Third person']}, keys: {}, modes: {},
};
const panels = document.querySelector('#panels');
const tabs = document.querySelector('#tabs');
const materials = ['Default', 'Solid', 'Shaded', 'Metallic', 'Glow', 'Bubble', 'Original'];
const removals = ['Flash', 'Smoke', 'Fog', 'Sky', 'Scope', 'Post processing', 'Teammates', 'Ragdolls'];
const esc = v => String(v).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const attr = esc;
const active = key => !!state.data[state.tab][key];
const shared = key => key === 'Night mode' ? 'night' : `${state.tab}:${key}`;
const colorDefaults = {'Player':'#96c83c','Player behind wall':'#3c78b4','Teammate':'#323232','Teammate behind wall':'#ffffff','Bounding box':'#ffffff','Health bar':'#78e150','Name':'#ffffff','Weapon icon':'#ffffff','Ammo':'#508cc8','Glow':'#b43c78','Skeleton':'#ffffaa','Visualize sounds':'#fa3f3f','Line of sight':'#ff0000','Visualize aimbot':'#0052e5','Visualize aimbot (safe point)':'#ff0000','Night mode':'#2b292e','Backtrack':'#323232','Props':'#ffffff'};
function checkbox(label, options={}) {
  const key=options.key || label;
  const color=options.color && (options.alwaysColor || active(key)) ? `<span class="color-wrap"><span class="color-fill" style="background:${attr(state.colors[shared(key)] || colorDefaults[label] || '#ffffff')}"></span><input type="color" data-color="${attr(key)}" aria-label="Цвет ${attr(label)}" value="${attr(state.colors[shared(key)] || colorDefaults[label] || '#ffffff')}"></span>` : '';
  const binding=options.bind ? `<button class="bind" data-bind="${attr(key)}" title="ЛКМ — назначить клавишу, ПКМ — выбрать режим">[${esc(state.keys[shared(key)] || '-')} ]</button>` : '';
  return `<div class="control"><input class="check" id="${attr(state.tab+'-'+key)}" type="checkbox" data-check="${attr(key)}" ${active(key)?'checked':''}><label for="${attr(state.tab+'-'+key)}">${esc(label)}</label>${binding}${color}</div>`;
}
function select(label, options, key=label, fallback=options[0]) {
  const id=shared('select:'+key), current=state.selects[id] ?? fallback;
  return `<div class="field">${label?`<label>${esc(label)}</label>`:''}<div class="menu-select"><button type="button" class="select-button" data-open-combo="${attr(id)}" aria-label="${attr(label || key)}" aria-haspopup="listbox" aria-expanded="false">${esc(current)}</button>${options.map(o=>`<span hidden data-combo-value="${attr(o)}"></span>`).join('')}</div></div>`;
}
function slider(label, value=100, min=1, max=100, suffix='%', displayScale=1) {
  const id=shared('slider:'+label), current=state.selects[id] ?? value;
  const percent=(current-min)*100/(max-min);
  return `<div class="field slider-field"><label>${esc(label)}</label><div class="slider-line" style="--value:${percent}%"><div class="slider-track"><div class="slider-fill"></div></div><input class="range" type="range" min="${min}" max="${max}" value="${current}" data-slider="${attr(id)}" data-display-scale="${displayScale}" aria-label="${attr(label)}"><span class="slider-value">${+(current*displayScale).toFixed(2)}${esc(suffix)}</span></div></div>`;
}
function multi(label, options, key=label, colorKey=null) {
  const id=shared('multi:'+key), chosen=state.multiselects[id] || [], summary=chosen.length ? chosen.join(', ') : '-';
  const color = colorKey ? `<span class="color-wrap"><span class="color-fill" style="background:${attr(state.colors[shared(colorKey)] || '#ffffff')}"></span><input type="color" data-color="${attr(colorKey)}" aria-label="Цвет ${attr(colorKey)}" value="${attr(state.colors[shared(colorKey)] || '#ffffff')}"></span>` : '';
  return `<div class="field"><div class="field-heading"><label>${esc(label)}</label>${color}</div><div class="multi"><button class="multi-button" type="button" data-multi-open="${attr(id)}" aria-haspopup="listbox" aria-expanded="false">${esc(summary)}</button>${options.map(o=>`<span hidden data-multi-value="${attr(o)}"></span>`).join('')}</div></div>`;
}
let currentPopup = null;
let popupAnchor = null;
function closePopup() {
  if (popupAnchor) popupAnchor.setAttribute('aria-expanded','false');
  currentPopup?.remove();
  currentPopup = null;
  popupAnchor = null;
}
function openPopup(anchor, type) {
  if (popupAnchor === anchor) { closePopup(); return; }
  closePopup();
  const id = type === 'combo' ? anchor.dataset.openCombo : anchor.dataset.multiOpen;
  const values = [...anchor.parentElement.querySelectorAll(type === 'combo' ? '[data-combo-value]' : '[data-multi-value]')]
    .map(item => type === 'combo' ? item.dataset.comboValue : item.dataset.multiValue);
  const rect = anchor.getBoundingClientRect();
  const scale = rect.width / anchor.offsetWidth || 1;
  const rowHeight = Math.max(20 * scale, matchMedia('(pointer: coarse)').matches ? 15 : 0);
  const height = Math.min(values.length,8) * rowHeight + 2;
  const popup = document.createElement('div');
  popup.className='option-popup'; popup.setAttribute('role','listbox');
  if(type === 'multi') popup.setAttribute('aria-multiselectable','true');
  popup.style.cssText=`left:${rect.left}px;top:${Math.max(0, Math.min(rect.bottom + scale, innerHeight - height - 3))}px;width:${rect.width}px;max-height:${height}px;--option-height:${rowHeight}px;--option-font:${Math.max(11 * scale, matchMedia('(pointer: coarse)').matches ? 8 : 0)}px`;
  const chosen = type === 'combo' ? (state.selects[id] ?? anchor.textContent) : (state.multiselects[id] || []);
  popup.innerHTML=values.map(v=>`<button type="button" role="option" data-option="${attr(v)}" aria-selected="${type==='combo'?chosen===v:chosen.includes(v)}">${esc(v)}</button>`).join('');
  const updateAirOptionAvailability = () => {
    if (type !== 'multi' || !values.includes('Stop on WASD release')) return;
    const view = popup.querySelector('[data-option="View angles"]');
    if (view) view.disabled = (state.multiselects[id] || []).includes('Stop on WASD release');
  };
  updateAirOptionAvailability();
  popup.addEventListener('click', event => {
    const option=event.target.closest('[data-option]'); if(!option)return;
    const value=option.dataset.option;
    if(type === 'combo') {
      state.selects[id]=value; anchor.textContent=value;
      closePopup();
      if(id.includes(' material')) render();
    } else {
      const old=state.multiselects[id] || [];
      state.multiselects[id]=old.includes(value) ? old.filter(v=>v!==value) : [...old,value];
      anchor.textContent=state.multiselects[id].join(', ') || '-';
      popup.querySelectorAll('[data-option]').forEach(item => item.setAttribute('aria-selected', String(state.multiselects[id].includes(item.dataset.option))));
      updateAirOptionAvailability();
      if (id.endsWith(':multi:Windows')) { closePopup(); render(); }
    }
  });
  document.body.append(popup); popupAnchor=anchor; currentPopup=popup;
  anchor.setAttribute('aria-expanded','true');
}
function modelGroup(name, behind=false, duration=false, displayName=name) {
  let out=checkbox(displayName,{key:name,color:true});
  if(behind) out+=checkbox(`${name} behind wall`,{color:true});
  if(active(name) || (behind && active(`${name} behind wall`))) {
    const fallback=name==='Backtrack' ? 'Solid' : name==='Ragdolls' && state.tab==='Teammate' ? 'Glow' : 'Default';
    out+=select('',materials,`${name} material`,fallback);
    const material = state.selects[shared('select:'+name+' material')] || fallback;
    if (['Shaded','Metallic','Glow','Bubble'].includes(material))
      out+=`<div class="control" style="justify-content:flex-end;margin-top:-31px;margin-right:1px;margin-bottom:10px;pointer-events:none"><span class="color-wrap" style="pointer-events:auto"><span class="color-fill" style="background:${attr(state.colors[shared(name+' secondary')] || '#ffffff')}"></span><input type="color" data-color="${attr(name+' secondary')}" aria-label="Secondary color" value="${attr(state.colors[shared(name+' secondary')] || '#ffffff')}"></span></div>`;
    if (duration) out+=slider('On shot duration',20,2,100,'');
  }
  return out;
}
function group(title, content, classes='full') {return `<fieldset class="group ${classes}"><legend>${esc(title)}</legend><div class="controls">${content}</div></fieldset>`}
function enemyModels(){return modelGroup('Player',true)+modelGroup('On shot',false,true)+modelGroup('Backtrack')+modelGroup('Ragdolls')+checkbox('Disable model occlusion')}
function teamModels(){return modelGroup('Teammate',true)+modelGroup('Ragdolls')+checkbox('Disable model occlusion')}
function localModels(){return modelGroup('Local player')+(active('Local player')?multi('Local player transparency',['Grenade','Scoped']):'')+modelGroup('Local player fake')+modelGroup('Hands')+modelGroup('Weapon viewmodel')+(active('Weapon viewmodel')?multi('Weapon viewmodel in',['First person','Third person']):'')}
function espFields() {
  let result=checkbox('Enable',{bind:true});
  if(state.tab==='Enemy') result+=checkbox('Dormant');
  const labels = state.tab==='Local' ? ['Bounding box','Health bar','Name','Flags','Weapon text','Weapon icon','Ammo','Skeleton'] : ['Bounding box','Health bar','Name','Flags','Distance','Skeleton','Weapon text','Weapon icon','Ammo'];
  for(const label of labels) result+=checkbox(label,{color:state.tab!=='Local'&&['Bounding box','Health bar','Name','Weapon icon','Ammo','Skeleton'].includes(label)});
  if(state.tab==='Enemy') {
    result=checkbox('Enable',{bind:true})+checkbox('Dormant')+checkbox('Bounding box',{color:true})+checkbox('Health bar',{color:true})+checkbox('Name',{color:true})+checkbox('Flags')+checkbox('Money')+checkbox('Distance')+checkbox('Skeleton',{color:true})+checkbox('Weapon text')+checkbox('Weapon icon',{color:true})+checkbox('Ammo',{color:true});
    result+=checkbox('Glow',{color:true})+checkbox('Line of sight',{color:true})+checkbox('Visualize sounds',{color:true})+checkbox('Out of FOV arrow',{color:true});
    if(active('Out of FOV arrow')) result+=slider('Arrow size',12,1,30,'')+slider('Arrow distance',100,1,100,'%');
    result+=checkbox('Hit marker')+checkbox('Hit marker sound')+checkbox('Visualize aimbot',{color:true})+checkbox('Visualize aimbot (safe point)',{color:true});
  }
  return result;
}
function sharedEspPanel(){
  let out=checkbox('Shared ESP',{bind:true});
  if(active('Shared ESP')) out+=checkbox('Shared ESP with other team')+checkbox('Restrict shared ESP updates');
  return out;
}
function worldPanel(){
  let out=checkbox('Night mode',{color:active('Night mode')})+checkbox('Weather');
  if(active('Weather')) out+=select('', ['Rain','Snow'], 'Weather type');
  return out+checkbox('Props',{color:true});
}
function effectsPanel(){
  let out=multi('Removals',removals)+select('Visual recoil adjustment',['Off','Remove shake','Remove all']);
  out+=slider('Transparent walls')+slider('Transparent props');
  out+=checkbox('Instant scope')+checkbox('Bullet tracers',{color:true})+checkbox('Bullet impacts');
  if(active('Bullet impacts')) out+=slider('Impact duration',4,1,20,'s');
  out+=checkbox('Modulate harmless molotovs',{color:true});
  if(active('Modulate harmless molotovs')) out+=slider('Molotov amount',0,0,100,'%');
  return out;
}
function otherPanel(){
  let out=checkbox('Radar reveal',{key:'Radar'})+checkbox('Grenades',{color:true})+checkbox('Grenade trajectory',{color:true});
  if(active('Grenade trajectory')) out+=checkbox('Grenade trajectory (hit)',{color:true});
  out+=checkbox('Grenade proximity warning');
  out+=checkbox('Inaccuracy overlay',{color:true})+checkbox('Recoil overlay')+checkbox('Crosshair')+checkbox('Penetration reticle');
  out+=checkbox('Indicators');
  if(active('Indicators')) {
    out+=multi('Windows',['Spectators','Hotkeys','Watermark','Logs']);
    const windows=state.multiselects[shared('multi:Windows')] || [];
    if(windows.includes('Watermark')) out+=multi('Watermark options',['Username','Server IP','Connection','Ping','FPS','Packet loss','Tickrate','Time']);
    if(windows.includes('Logs')) out+=multi('Log options',['Weapon purchases','Damage dealt']);
    out+=multi('Feature indicators',['Force safe point','Force body aim','Ping spike','Double tap','Duck peek assist','Freestanding','On shot anti-aim','Minimum damage override','Hitchance override']);
  }
  return out;
}
function itemChams(key, label) {
  let out=checkbox(label,{key,color:true});
  if(active(key)) out+=select('',materials,key+' material',key==='Weapon behind wall'?'Solid':'Default');
  return out;
}
function espOptions(group, labels) {
  return labels.map(label=>checkbox(label,{key:group+' ESP: '+label,color:true})).join('');
}
function weaponPanel() {
  return checkbox('Enable',{key:'Weapon enable',bind:true})+espOptions('Weapon',['Icon','Text','Glow','Ammo','Distance'])+
    modelGroup('Weapons',false,false,'Chams visible')+
    itemChams('Weapon behind wall','Chams behind wall');
}
function bombPanel() {
  return checkbox('Enable',{key:'C4 enable',bind:true})+espOptions('C4',['Box','Text','Timer','Glow','Distance'])+
    itemChams('C4 visible','Chams visible')+itemChams('C4 behind wall','Chams behind wall');
}
function worldOtherPanel() {
  return checkbox('Enable',{key:'Hostages enable',bind:true})+espOptions('Hostages',['Box','Text','Health','Glow','Distance'])+
    itemChams('Hostages visible','Chams visible')+itemChams('Hostages behind wall','Chams behind wall');
}
function grenadePanel() {
  return checkbox('Enable',{key:'Grenades enable',bind:true})+espOptions('Grenades',['Icon','Text','Glow','Distance'])+
    itemChams('Grenades visible','Chams visible')+itemChams('Grenades behind wall','Chams behind wall');
}
// Browser-only MISC controls follow the native grouped selector.
function bindRow(label) {
  return `<div class="control"><label>${esc(label)}</label><button class="bind" data-bind="${attr(label)}" title="ЛКМ — назначить клавишу, ПКМ — выбрать режим">[${esc(state.keys[shared(label)] || '-')} ]</button></div>`;
}
function previewButton(label) {
  return `<div class="field action-field"><button type="button" class="action-button" title="Только превью">${esc(label)}</button></div>`;
}
function miscCombatPanel() {
  let out=checkbox('Automatic weapons');
  if(active('Automatic weapons')) out+=slider('Weapon delay',0,0,200,'ms');
  out+=checkbox('Quick switch')+checkbox('Super toss')+checkbox('Automatic grenade release',{bind:active('Automatic grenade release')});
  if(active('Automatic grenade release')) out+=slider('Minimum grenade damage',50,1,50,'');
  return out+checkbox('Last second defuse',{bind:active('Last second defuse')});
}
function viewGearRow(name, id) {
  return `<div class="control view-gear-row"><label>${esc(name)}</label><button type="button" class="view-gear" data-view-gear="${attr(id)}" aria-label="${attr(name)} settings" aria-expanded="false">⚙</button></div>`;
}
function viewPanel() {
  return viewGearRow('Viewmodel','viewmodel')+viewGearRow('FOV changer','fov')+viewGearRow('Thirdperson options','thirdperson')+bindRow('Free look');
}
function viewPopupContents(kind) {
  if(kind==='fov') return slider('Override FOV',90,1,135,'°')+slider('Override zoom FOV',100,0,100,'%');
  if(kind==='thirdperson') {
    let out=checkbox('Thirdperson',{bind:active('Thirdperson')});
    if(active('Thirdperson')) out+=slider('Distance',100,0,150,'');
    return out+checkbox('Thirdperson on death')+checkbox('Avoid collision');
  }
  let out=checkbox('Viewmodel FOV');
  if(active('Viewmodel FOV')) out+=slider('Viewmodel FOV',68,0,120,'°');
  out+=checkbox('Viewmodel changer');
  if(active('Viewmodel changer')) out+=slider('X',0,-100,100,'',0.1)+slider('Y',0,-100,100,'',0.1)+slider('Z',0,-100,100,'',0.1);
  out+=checkbox('Roll');
  if(active('Roll')) out+=slider('Roll',0,-180,180,'°')+slider('Pitch',0,-180,180,'°')+slider('Yaw',0,-180,180,'°');
  out+=checkbox('Custom bob / sway');
  if(active('Custom bob / sway')) out+=slider('Sideways bob',40,0,200,'',0.01)+slider('Vertical bob',25,0,200,'',0.01)+slider('Weapon lowering',2100,0,3000,'',0.01)+slider('Bob cycle',98,0,200,'',0.01)+slider('Weapon sway',100,0,200,'',0.01)+slider('Sway interpolation',10,0,200,'',0.01);
  return out;
}
function openViewPopup(anchor, kind) {
  if(popupAnchor===anchor) { closePopup(); return; }
  closePopup();
  const menu=document.querySelector('.menu'), menuRect=menu.getBoundingClientRect(), rect=anchor.getBoundingClientRect();
  const scale=menuRect.width/menu.offsetWidth || 1;
  const popup=document.createElement('section');
  popup.className='view-settings-popup';
  popup.setAttribute('aria-label',kind==='fov'?'FOV changer settings':kind==='thirdperson'?'Thirdperson options':'Viewmodel settings');
  const x=Math.min(menu.offsetWidth-270,Math.max(4,(rect.right-menuRect.left)/scale+5));
  const y=Math.min(menu.offsetHeight-220,Math.max(5,(rect.top-menuRect.top)/scale));
  popup.style.left=`${x}px`; popup.style.top=`${y}px`;
  const repaint=()=>{ const scroll=popup.scrollTop; popup.innerHTML=viewPopupContents(kind); popup.scrollTop=scroll; };
  repaint();
  popup.addEventListener('change',event=>{
    if(event.target.dataset.check) { state.data.Misc[event.target.dataset.check]=event.target.checked; repaint(); }
  });
  popup.addEventListener('input',event=>{
    const input=event.target; if(!input.dataset.slider)return;
    state.selects[input.dataset.slider]=input.value;
    input.parentElement.style.setProperty('--value',`${(input.value-input.min)*100/(input.max-input.min)}%`);
    const text=input.nextElementSibling, suffix=text.textContent.replace(/^-?[0-9.]+/,'');
    text.textContent=+(input.value*(Number(input.dataset.displayScale)||1)).toFixed(2)+suffix;
  });
  menu.append(popup); popupAnchor=anchor; currentPopup=popup;
  anchor.setAttribute('aria-expanded','true');
}
function miscGeneralPanel() {
  let out='';
  for(const label of ['Clan tag spammer']) out+=checkbox(label);
  out+=checkbox('Ping spike',{bind:true});
  if(active('Ping spike')) out+=slider('Ping spike amount',100,1,200,'ms');
  out+=checkbox('Persistent kill feed')+checkbox('Disable sv_pure')+checkbox('Console filter')+checkbox('Draw console output');
  return out+previewButton('Steal player name');
}
function matchmakingPanel() {
  return checkbox('Reveal competitive ranks')+checkbox('Reveal Overwatch players')+checkbox('Auto-accept matchmaking')+previewButton('Dump MM wins');
}
function movementPanel() {
  let out=checkbox('Bunny hop')+checkbox('Air strafe');
  if(active('Air strafe')) {
    out+=multi('Options',['View angles','Movement keys','Avoid collisions','Legit','Stop on WASD release'])+slider('Air strafe smoothing',70,0,100,'%');
  }
  out+=checkbox('Standalone quick stop')+checkbox('Infinite duck')+checkbox('No fall damage');
  return out+checkbox('Blockbot',{bind:true})+checkbox('Jump at edge',{bind:true})+select('Air duck',['Off','On','Spam','Fake','On land']);
}
function settingsPanel() {
  let out=bindRow('Menu key');
  out+=`<div class="control"><label>Menu color</label><span class="color-wrap"><span class="color-fill" style="background:${attr(state.colors[shared('Menu color')] || '#a7ce27')}"></span><input type="color" data-color="Menu color" aria-label="Цвет Menu color" value="${attr(state.colors[shared('Menu color')] || '#a7ce27')}"></span></div>`;
  out+=select('DPI scale',['100%','125%','150%','175%','200%']);
  return out+previewButton('Reset menu layout')+previewButton('Unload');
}
function menuOtherPanel() {
  return checkbox('Lock menu layout')+checkbox('Low FPS warning')+checkbox('Hide from OBS');
}
function advancedSettingsPanel() {
  let out='';
  for(const label of ['Anti-untrusted','Unlock hidden cvars','Allow custom game events','Multithreading']) out+=checkbox(label);
  for(const label of ['sv_maxusrcmdprocessticks_holdaim','Rebuy fix','Fix viewmodel lag','Fix networking','Fix animations','Faster grenade toss']) out+=checkbox(label);
  out+=slider('sv_maxunlag2',200,200,1000,'ms')+slider('sv_maxusrcmdprocessticks2',16,4,62,'')+slider('sv_clockcorrection_msecs2',30,0,1000,'ms');
  return out;
}
function render() {
  closePopup();
  const scrolls=[...panels.querySelectorAll('.controls')].map(x=>x.scrollTop);
  document.querySelector('.selector').hidden = false;
  tabs.classList.toggle('misc-tabs', state.section==='Misc');
  document.querySelectorAll('[data-section]').forEach(button=>button.classList.toggle('active',button.dataset.section===state.section));
  const choices=state.section==='Misc'?['Main','General','Settings']:['Enemy','Teammate','Local','Weapon','World'];
  const selected=state.section==='Misc'?state.miscTab:state.tab;
  tabs.innerHTML=choices.map(name=>`<button type="button" role="tab" aria-label="${name}" title="${name}" data-tab="${name}" aria-selected="${selected===name}" class="${selected===name?'selected':''}"><svg aria-hidden="true" viewBox="0 0 48 48"><use href="category-icons.svg?v=2#${name.toLowerCase()}"></use></svg></button>`).join('');
  panels.classList.toggle('misc-layout', state.section==='Misc');
  panels.classList.toggle('world-layout', state.tab==='World');
  panels.classList.toggle('weapon-layout', state.tab==='Weapon');
  if(state.section==='Misc') {
    if(state.miscTab==='Main') {
      panels.innerHTML=`<div class="panel-column">${group('Miscellaneous',miscCombatPanel(),'misc-page')}</div><div class="panel-column">${group('Movement',movementPanel(),'misc-page')}</div>`;
    } else if(state.miscTab==='General') {
      panels.innerHTML=`<div class="panel-column">${group('View',viewPanel(),'misc-view')}${group('Miscellaneous',miscGeneralPanel(),'misc-general')}</div><div class="panel-column">${group('Matchmaking',matchmakingPanel(),'misc-page')}</div>`;
    } else {
      panels.innerHTML=`<div class="panel-column">${group('Settings',settingsPanel(),'misc-page')}</div><div class="panel-column">${group('Menu other',menuOtherPanel(),'menu-other')}${group('Other settings',advancedSettingsPanel(),'other-settings')}</div>`;
    }
  } else if(state.tab==='World') {
    panels.innerHTML=`<div class="panel-column">${group('World',worldPanel(),'world')}${group('Effects',effectsPanel(),'effects')}</div><div class="panel-column">${group('Other ESP',otherPanel(),'other')}</div>`;
  } else if(state.tab==='Weapon') {
    panels.innerHTML=`<div class="panel-column">${group('Weapon',weaponPanel(),'weapon')}${group('Grenades',grenadePanel(),'dropped-grenades')}</div><div class="panel-column">${group('C4',bombPanel(),'c4')}${group('Hostages',worldOtherPanel(),'world-items')}</div>`;
  } else {
    const model=state.tab==='Enemy'?enemyModels():state.tab==='Teammate'?teamModels():localModels();
    panels.innerHTML=`<div class="panel-column">${group('Player ESP',espFields())}</div><div class="panel-column">${group('Colored models',model,state.tab==='Enemy'?'enemy-models':'full')}${state.tab==='Enemy'?group('Other ESP',sharedEspPanel(),'enemy-other'):''}</div>`;
  }
  [...panels.querySelectorAll('.controls')].forEach((x,i)=>{x.scrollTop=scrolls[i]||0});
}
tabs.addEventListener('click',e=>{const btn=e.target.closest('[data-tab]');if(btn){if(state.section==='Misc')state.miscTab=btn.dataset.tab;else {state.tab=btn.dataset.tab;state.visualsTab=state.tab}panels.innerHTML='';render()}});
document.querySelector('.sidebar').addEventListener('click',e=>{const button=e.target.closest('[data-section]');if(!button || button.dataset.section===state.section)return;state.section=button.dataset.section;state.tab=state.section==='Misc'?'Misc':state.visualsTab;panels.innerHTML='';render()});
panels.addEventListener('change',e=>{
  const el=e.target;
  if(el.dataset.check){state.data[state.tab][el.dataset.check]=el.checked;render()}
  else if(el.dataset.color){state.colors[shared(el.dataset.color)]=el.value;el.previousElementSibling.style.background=el.value}
});
panels.addEventListener('input',e=>{if(e.target.dataset.slider){state.selects[e.target.dataset.slider]=e.target.value; e.target.parentElement.style.setProperty('--value',`${(e.target.value-e.target.min)*100/(e.target.max-e.target.min)}%`); const text=e.target.nextElementSibling;const suffix=text.textContent.replace(/^[0-9.]+/,'');text.textContent=+(e.target.value*(Number(e.target.dataset.displayScale)||1)).toFixed(2)+suffix}});
panels.addEventListener('click',e=>{
  const gear=e.target.closest('[data-view-gear]'); if(gear){openViewPopup(gear,gear.dataset.viewGear);return}
  const combo=e.target.closest('[data-open-combo]'); if(combo){openPopup(combo,'combo');return}
  const mb=e.target.closest('[data-multi-open]'); if(mb){openPopup(mb,'multi');return}
  const bind=e.target.closest('[data-bind]');if(bind){bind.textContent='[ ... ]';bind.classList.add('capturing');const id=shared(bind.dataset.bind);const capture=event=>{event.preventDefault();state.keys[id]=event.key==='Escape'?'-':event.key.toUpperCase().replace('CONTROL','CTRL').replace(' ','SPACE').slice(0,6);window.removeEventListener('keydown',capture,true);render()};window.addEventListener('keydown',capture,true)}
});
panels.addEventListener('contextmenu',e=>{
  const bind=e.target.closest('[data-bind]');if(!bind)return;e.preventDefault();document.querySelector('.hotkey-menu')?.remove();const id=shared(bind.dataset.bind);const menu=document.createElement('div');menu.className='hotkey-menu';menu.style.left=`${Math.min(e.clientX,innerWidth-130)}px`;menu.style.top=`${Math.min(e.clientY,innerHeight-140)}px`;menu.innerHTML=['Always on','On hotkey','Toggle','Off hotkey'].map(v=>`<button class="${(state.modes[id]||'Always on')===v?'chosen':''}" data-mode="${v}">${v}</button>`).join('');document.body.append(menu);menu.onclick=ev=>{if(ev.target.dataset.mode)state.modes[id]=ev.target.dataset.mode;menu.remove()};
});
document.addEventListener('click',e=>{if(!e.target.closest('.option-popup, .view-settings-popup, [data-view-gear], [data-multi-open], [data-open-combo]'))closePopup();if(!e.target.closest('.hotkey-menu')&&!e.target.closest('[data-bind]'))document.querySelector('.hotkey-menu')?.remove()});
document.addEventListener('keydown',e=>{if(e.key==='Escape')closePopup()});
panels.addEventListener('scroll',closePopup,true);
window.addEventListener('resize',closePopup);
render();

function fitMenu() {
  const viewport = window.visualViewport;
  const width = viewport ? viewport.width : window.innerWidth;
  const height = viewport ? viewport.height : window.innerHeight;
  const scale = Math.min(1, Math.max(0.1, (width - 8) / 824), Math.max(0.1, (height - 8) / 890));
  document.documentElement.style.setProperty('--menu-scale', scale.toFixed(4));
  document.body.classList.toggle('touch-dpi', scale < 0.70);
}
window.addEventListener('resize', fitMenu);
window.visualViewport?.addEventListener('resize', fitMenu);
fitMenu();
