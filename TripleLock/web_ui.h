#pragma once
// Interface d'administration servie par l'ESP32 (HTML + CSS + JS sans dépendance).
// Les noms et détails venant du terminal sont toujours échappés avant affichage (anti-XSS).

static const char INDEX_HTML[] = R"DGHTML(<!doctype html>
<html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>TripleLock</title>
<style>
:root{--bg:#0e1316;--card:#162026;--line:#25323a;--fg:#e6edf0;--mut:#8fa1aa;--acc:#3cc5b0;--ok:#3ccf7a;--warn:#f0b35a;--bad:#ff5c6c}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{display:flex;align-items:center;gap:12px;padding:12px 20px;border-bottom:1px solid var(--line);flex-wrap:wrap}
header h1{font-size:18px;margin:0;letter-spacing:.02em}
nav{display:flex;gap:4px;margin-left:auto;flex-wrap:wrap}
nav button{background:none;border:0;color:var(--mut);padding:8px 12px;border-radius:8px;cursor:pointer;font:inherit}
nav button.on{background:var(--card);color:var(--fg)}
main{max-width:1040px;margin:0 auto;padding:20px;display:grid;gap:16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px;min-width:0}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px}
.k{color:var(--mut);font-size:12px;text-transform:uppercase;letter-spacing:.06em;margin-bottom:4px}
.v{font-size:20px;font-weight:600}
.led{width:18px;height:18px;border-radius:50%;display:inline-block;vertical-align:-3px;background:#000;box-shadow:0 0 14px currentColor;margin-right:6px}
button.b,a.b{display:inline-block;background:var(--acc);color:#04201b;border:0;border-radius:8px;padding:8px 14px;font:inherit;font-weight:600;cursor:pointer;text-decoration:none}
.s{background:transparent!important;border:1px solid var(--line)!important;color:var(--fg)!important}
.d{background:var(--bad)!important;color:#fff!important}
button:focus-visible,input:focus-visible,select:focus-visible,a:focus-visible{outline:2px solid var(--acc);outline-offset:2px}
input,select{background:#0a0f12;border:1px solid var(--line);color:var(--fg);border-radius:8px;padding:8px 10px;font:inherit}
table{width:100%;border-collapse:collapse;font-size:14px}
th,td{text-align:left;padding:8px;border-bottom:1px solid var(--line);vertical-align:top}
th{color:var(--mut);font-size:12px;text-transform:uppercase;font-weight:600}
td.n{white-space:nowrap;font-variant-numeric:tabular-nums}
code{font-family:ui-monospace,Consolas,monospace;font-size:13px}
.pill{display:inline-block;padding:2px 9px;border-radius:99px;font-size:12px;font-weight:600;background:#22303a;white-space:nowrap}
.p-ok{background:#123d27;color:var(--ok)}.p-warn{background:#3d2e12;color:var(--warn)}.p-bad{background:#401820;color:var(--bad)}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
.hide{display:none!important}
#login{max-width:380px;margin:12vh auto}
.msg{color:var(--bad);min-height:1.5em}
.alert{border-color:var(--bad);background:#2a1419}
.info{border-color:var(--warn);background:#2a2212}
.steps{display:flex;gap:6px;margin-bottom:8px}.steps i{flex:1;height:6px;border-radius:3px;background:var(--line)}.steps i.on{background:var(--acc)}
.scroll{overflow-x:auto}
.span{grid-column:1/-1}
</style></head><body>

<section id="login" class="card">
  <h1 style="margin:0 0 4px">TripleLock</h1>
  <div class="k">Administration du terminal</div>
  <form id="lf" style="display:grid;gap:10px;margin-top:12px">
    <input id="lu" placeholder="Identifiant" autocomplete="username" required>
    <input id="lp" type="password" placeholder="Mot de passe" autocomplete="current-password" required>
    <button class="b">Se connecter</button>
    <div class="msg" id="lm"></div>
  </form>
</section>

<div id="app" class="hide">
<header>
  <h1>TripleLock</h1><span id="conn" class="pill">Connexion…</span>
  <nav>
    <button data-t="dash" class="on">Tableau de bord</button>
    <button data-t="users">Utilisateurs</button>
    <button data-t="logs">Journal</button>
    <button data-t="set">Paramètres</button>
    <button id="out">Déconnexion</button>
  </nav>
</header>
<main>
  <div id="banner" class="card alert hide"></div>
  <div id="pwwarn" class="card info hide">Le mot de passe par défaut est toujours actif. Changez-le dans <b>Paramètres</b>.</div>

  <section data-p="dash" class="grid">
    <div class="card"><div class="k">État</div><div class="v" id="st">—</div></div>
    <div class="card"><div class="k">LED du terminal</div><div class="v"><span class="led" id="led"></span><code id="ledt"></code></div></div>
    <div class="card"><div class="k">Présence</div><div class="v" id="pr">—</div></div>
    <div class="card"><div class="k">Lockdown</div><div class="v" id="lk">—</div>
      <div class="row" style="margin-top:10px"><button class="b d" id="lkon">Verrouiller</button><button class="b s" id="lkoff">Lever</button></div></div>
    <div class="card"><div class="k">Réseau</div><div class="v" id="net">—</div></div>
    <div class="card"><div class="k">Système</div><div id="sys">—</div>
      <div class="row" style="margin-top:10px"><button class="b s" id="test">Tester LED et buzzer</button></div></div>
    <div class="card span"><div class="k">Derniers événements</div>
      <div class="scroll"><table><tbody id="recent"></tbody></table></div></div>
  </section>

  <section data-p="users" class="hide" style="display:grid;gap:16px">
    <div class="card"><div class="k">Ajouter un utilisateur</div>
      <form id="ef" class="row" style="margin-top:8px">
        <input id="en" placeholder="Nom" maxlength="20" required>
        <select id="er"><option value="1">Résident</option><option value="2">Invité</option><option value="0">Admin</option></select>
        <label class="row" style="gap:6px"><input type="checkbox" id="ed"> Doigt de contrainte</label>
        <button class="b">Démarrer l'enrôlement</button>
      </form>
      <div id="ep" class="hide" style="margin-top:14px">
        <div class="steps" id="es"></div>
        <p id="em" style="margin:0 0 10px"></p>
        <button class="b s" id="ec">Annuler</button>
      </div>
    </div>
    <div class="card scroll"><table>
      <thead><tr><th>Nom</th><th>Rôle</th><th>Badge</th><th>Empreinte</th><th>Passages</th><th>Statut</th><th></th></tr></thead>
      <tbody id="ut"></tbody></table></div>
  </section>

  <section data-p="logs" class="hide card">
    <div class="row" style="margin-bottom:10px">
      <select id="lfil"><option value="">Tous les événements</option><option value="acc">Accès</option><option value="alert">Alertes</option><option value="adm">Administration et système</option></select>
      <button class="b s" id="lr">Actualiser</button>
      <a class="b s" href="/api/logs.csv">Exporter en CSV</a>
    </div>
    <div class="scroll"><table>
      <thead><tr><th>Date</th><th>Événement</th><th>Utilisateur</th><th>Détail</th></tr></thead>
      <tbody id="lt"></tbody></table></div>
  </section>

  <section data-p="set" class="hide card">
    <div class="k">Mot de passe administrateur</div>
    <form id="pf" style="display:grid;gap:10px;max-width:380px;margin-top:8px">
      <input id="po" type="password" placeholder="Mot de passe actuel" autocomplete="current-password" required>
      <input id="pn" type="password" placeholder="Nouveau mot de passe (10 caractères min.)" minlength="10" maxlength="64" autocomplete="new-password" required>
      <button class="b">Enregistrer</button>
      <div id="pm" class="msg"></div>
    </form>
  </section>
</main>
</div>

<script>
const $=s=>document.querySelector(s), $$=s=>document.querySelectorAll(s);
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const ROLES=['Admin','Résident','Invité'];
const STATES={IDLE:'Veille',WAIT_FINGER:'Attente empreinte',GRANTED:'Accès autorisé',DENIED:'Refusé',LOCKDOWN:'Lockdown',ENROLL:'Enrôlement'};
const LABEL={ACCES_OK:'Accès autorisé',ACCES_REFUSE:'Accès refusé',BADGE_INCONNU:'Badge inconnu',BADGE_NON_SUPPORTE:'Badge non supporté',
 BADGE_REVOQUE:'Badge révoqué',CLONE:'Badge cloné',CONTRAINTE:'Contrainte',LOCKDOWN:'Lockdown',FIN_LOCKDOWN:'Fin du lockdown',
 TENTATIVE_LOCKDOWN:'Tentative en lockdown',INTRUSION:'Intrusion',RODEUR:'Présence suspecte',ENROLEMENT:'Enrôlement',
 ENROLEMENT_ECHEC:'Enrôlement échoué',REVOCATION:'Révocation',SUPPRESSION:'Suppression',LOGIN_OK:'Connexion admin',
 LOGIN_ECHEC:'Connexion échouée',LOGIN_BLOQUE:'Connexion bloquée',MOT_DE_PASSE:'Mot de passe modifié',DEMARRAGE:'Démarrage',
 WIFI_OK:'WiFi connecté',WIFI_PERDU:'WiFi perdu',CAPTEUR:'Capteur absent',TEST:'Test'};
const ALERT=['CLONE','CONTRAINTE','LOCKDOWN','INTRUSION','RODEUR','TENTATIVE_LOCKDOWN','BADGE_REVOQUE','LOGIN_BLOQUE','CAPTEUR'];
const ACC=['ACCES_OK','ACCES_REFUSE','BADGE_INCONNU','BADGE_NON_SUPPORTE'];
const grp=t=>ALERT.includes(t)?'alert':ACC.includes(t)?'acc':'adm';
const cls=t=>t==='ACCES_OK'?'p-ok':ALERT.includes(t)?'p-bad':ACC.includes(t)?'p-warn':'';
const fmt=s=>{s=Math.max(0,s|0);const h=s/3600|0,m=(s%3600)/60|0,x=s%60;return (h?h+' h ':'')+(h||m?m+' min ':'')+x+' s'};

async function api(path,body){
  const o={headers:{'X-TripleLock':'1'}};
  if(body){o.method='POST';o.body=new URLSearchParams(body)}
  const r=await fetch(path,o);
  if(r.status===401){showLogin();throw new Error('session')}
  return r.json();
}

// ----- connexion -----
function showLogin(){$('#app').classList.add('hide');$('#login').classList.remove('hide');if(ws)ws.close()}
$('#lf').onsubmit=async e=>{
  e.preventDefault();$('#lm').textContent='';
  const r=await fetch('/api/login',{method:'POST',headers:{'X-TripleLock':'1'},body:new URLSearchParams({user:$('#lu').value,pass:$('#lp').value})});
  const j=await r.json();
  if(j.ok){$('#lp').value='';start(j.mustChange)}else $('#lm').textContent=j.error||'Échec de la connexion';
};
$('#out').onclick=async()=>{try{await api('/api/logout',{})}catch(e){}showLogin()};

function start(mustChange){
  $('#login').classList.add('hide');$('#app').classList.remove('hide');
  $('#pwwarn').classList.toggle('hide',!mustChange);
  if(mustChange)tab('set');
  connect();loadLogs();loadUsers();
}

// ----- onglets -----
function tab(t){
  $$('nav [data-t]').forEach(b=>b.classList.toggle('on',b.dataset.t===t));
  $$('[data-p]').forEach(p=>p.classList.toggle('hide',p.dataset.p!==t));
  if(t==='users')loadUsers();
  if(t==='logs')loadLogs();
}
$$('nav [data-t]').forEach(b=>b.onclick=()=>tab(b.dataset.t));

// ----- temps réel -----
let ws=null,wsDelay=1000;
function connect(){
  ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
  ws.onopen=()=>{wsDelay=1000;$('#conn').textContent='En direct';$('#conn').className='pill p-ok'};
  ws.onclose=()=>{
    $('#conn').textContent='Hors ligne';$('#conn').className='pill p-bad';
    if(!$('#app').classList.contains('hide'))setTimeout(()=>api('/api/me').then(connect).catch(()=>{}),wsDelay=Math.min(wsDelay*2,15000));
  };
  ws.onmessage=e=>{
    const m=JSON.parse(e.data);
    if(m.type==='status')status(m);
    else if(m.type==='log')addLog(m.entry,true);
    else if(m.type==='enroll')enroll(m);
  };
}

function status(s){
  $('#st').textContent=STATES[s.state]||s.state;
  $('#led').style.color=s.led;$('#led').style.background=s.led;$('#ledt').textContent=s.led;
  $('#pr').textContent=s.present?'Quelqu’un est devant':'Personne';
  const l=s.lockdown;
  $('#lk').textContent=l.active?(l.manual?'Actif (admin)':'Actif, encore '+fmt(l.remaining)):'Inactif';
  $('#net').textContent=s.wifi?s.ip+' · '+s.rssi+' dBm':'Hors ligne';
  const okc=b=>b?'<span class="pill p-ok">OK</span>':'<span class="pill p-bad">absent</span>';
  $('#sys').innerHTML='Heure : '+esc(s.time)+'<br>En marche depuis '+fmt(s.uptime)+'<br>'+s.users+' utilisateur(s) · '+s.fails+' échec(s) en cours'+
    '<br>Empreinte '+okc(s.fpOk)+' RFID '+okc(s.rfidOk)+' Écran '+okc(s.oledOk)+'<br>Firmware '+esc(s.version);
  if(s.enroll&&s.enroll.active)enroll(s.enroll);
}

// ----- utilisateurs et enrôlement -----
async function loadUsers(){
  const u=await api('/api/users');
  $('#ut').innerHTML=u.length?u.map(x=>`<tr><td>${esc(x.name)}</td><td>${ROLES[x.role]||'?'}</td><td><code>${esc(x.uid)}</code></td>
    <td class="n">#${x.finger}${x.duress?' + contrainte':''}</td><td class="n">${x.counter}</td>
    <td>${x.revoked?'<span class="pill p-bad">Révoqué</span>':'<span class="pill p-ok">Actif</span>'}</td>
    <td><div class="row">${x.revoked?'':`<button class="b s" data-rv="${x.id}">Révoquer</button>`}<button class="b d" data-del="${x.id}">Supprimer</button></div></td></tr>`).join('')
    :'<tr><td colspan="7">Aucun utilisateur pour l’instant. Ajoutez-en un avec le formulaire ci-dessus.</td></tr>';
}
$('#ut').onclick=async e=>{
  const rv=e.target.dataset.rv,del=e.target.dataset.del;
  if(rv&&confirm('Révoquer ce badge ? Il ne pourra plus ouvrir.')){await api('/api/users/revoke',{id:rv});loadUsers()}
  if(del&&confirm('Supprimer cet utilisateur et ses empreintes ?')){await api('/api/users/delete',{id:del});loadUsers()}
};
$('#ef').onsubmit=async e=>{
  e.preventDefault();
  const r=await api('/api/enroll',{name:$('#en').value,role:$('#er').value,duress:$('#ed').checked?1:0});
  if(!r.ok)alert(r.error);else $('#en').value='';
};
$('#ec').onclick=()=>api('/api/enroll/cancel',{});
function enroll(m){
  $('#ep').classList.toggle('hide',!m.active&&!m.msg);
  const n=m.steps||4;
  $('#es').innerHTML=Array.from({length:n},(_,i)=>`<i class="${m.done||i<m.step?'on':''}"></i>`).join('');
  $('#em').textContent=m.msg||'';
  $('#ec').classList.toggle('hide',!m.active);
  if(!m.active)loadUsers();
}

// ----- journal -----
let logs=[];
const row=l=>`<tr><td class="n">${esc(l.date==='-'?'+'+fmt(l.up):l.date)}</td><td><span class="pill ${cls(l.type)}">${esc(LABEL[l.type]||l.type)}</span></td><td>${esc(l.who)}</td><td>${esc(l.detail)}</td></tr>`;
async function loadLogs(){logs=await api('/api/logs?limit=200');renderLogs()}
function renderLogs(){
  const f=$('#lfil').value;
  $('#lt').innerHTML=logs.filter(l=>!f||grp(l.type)===f).map(row).join('')||'<tr><td colspan="4">Aucun événement.</td></tr>';
  $('#recent').innerHTML=logs.slice(0,8).map(row).join('')||'<tr><td>Aucun événement.</td></tr>';
}
function addLog(l,live){
  logs.unshift(l);if(logs.length>300)logs.pop();renderLogs();
  if(live&&ALERT.includes(l.type)){
    const b=$('#banner');
    b.innerHTML=`<div class="row"><b>${esc(LABEL[l.type]||l.type)}</b><span>${esc(l.who)} ${esc(l.detail)}</span><button class="b s" style="margin-left:auto" id="bok">OK</button></div>`;
    b.classList.remove('hide');$('#bok').onclick=()=>b.classList.add('hide');
  }
}
$('#lfil').onchange=renderLogs;
$('#lr').onclick=loadLogs;

// ----- commandes -----
$('#lkon').onclick=()=>api('/api/lockdown',{on:1});
$('#lkoff').onclick=()=>api('/api/lockdown',{on:0});
$('#test').onclick=()=>api('/api/test',{});
$('#pf').onsubmit=async e=>{
  e.preventDefault();$('#pm').textContent='';
  const r=await api('/api/password',{old:$('#po').value,new:$('#pn').value});
  if(r.ok){$('#po').value=$('#pn').value='';$('#pm').style.color='var(--ok)';$('#pm').textContent='Mot de passe enregistré.';$('#pwwarn').classList.add('hide')}
  else{$('#pm').style.color='';$('#pm').textContent=r.error}
};

api('/api/me').then(j=>start(j.mustChange)).catch(()=>showLogin());
</script>
</body></html>)DGHTML";
