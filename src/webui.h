// Page de réglages servie par l'écran. Elle se construit toute seule à partir de la table SETTINGS.
#pragma once
#include <stdlib.h>
#include <string>
#include "app.h"

inline std::string json_text(const std::string &s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += (uint8_t)c < 32 ? ' ' : c;
    }
    return out + "\"";
}

inline std::string config_json(const std::string &wifi_name) {
    std::string out = "{\"version\":" + json_text(FW_VERSION) + ",\"wifi\":" + json_text(wifi_name) + ",\"reglages\":[";
    for (int i = 0; i < SETTING_COUNT; i++) {
        const Setting &s = SETTINGS[i];
        out += std::string(i ? "," : "") + "{\"cle\":" + json_text(s.key) + ",\"groupe\":" + json_text(s.group) + ",\"nom\":" + json_text(s.label) +
               ",\"min\":" + std::to_string(s.min) + ",\"max\":" + std::to_string(s.max) + ",\"valeur\":" + std::to_string(setting((SettingId)i)) +
               ",\"choix\":" + json_text(s.names ? s.names : "") + "}";
    }
    return out + "]}";
}

// Texte reçu de la page -> valeur autorisée. false si ce n'est pas un nombre entier dans les limites.
inline bool config_number(const char *text, SettingId id, int *value) {
    char *end;
    long v = strtol(text, &end, 10);
    if (end == text || *end || v < -100000 || v > 100000 || !setting_valid(id, (int)v)) return false;
    *value = (int)v;
    return true;
}

static const char WEBUI_PAGE[] = R"HTML(<!doctype html>
<html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Mirette</title>
<style>
:root{color-scheme:dark;--s1:#17171d;--s2:#2e2e38;--ink:#f5f5f7;--ink2:#b3b3be;--a:#ff7a45;--b:#ff2e7e}
*{box-sizing:border-box}
body{margin:0;background:#0b0b0f radial-gradient(120% 340px at 50% -80px,rgba(255,46,126,.28),transparent) no-repeat;color:var(--ink);font:17px/1.5 system-ui,-apple-system,sans-serif}
main{max-width:560px;margin:0 auto;padding:28px 16px 120px}
h1{margin:0;font-size:32px}h2{margin:32px 0 8px;font-size:20px}p{margin:4px 0;color:var(--ink2)}
.row{display:flex;align-items:center;justify-content:space-between;gap:16px;min-height:60px;border-bottom:1px solid var(--s2)}
.row label{flex:1}
select,input{font:inherit;color:var(--ink);background:var(--s1);border:1px solid var(--s2);border-radius:12px;min-height:46px;padding:0 12px;max-width:58%}
input[type=range]{accent-color:var(--a);padding:0;border:0;background:none;width:44%}
output{min-width:3ch;text-align:right;font-variant-numeric:tabular-nums}
.bar{position:fixed;left:0;right:0;bottom:0;padding:12px 16px calc(12px + env(safe-area-inset-bottom));background:#0b0b0f;border-top:1px solid var(--s2)}
.bar div{max-width:528px;margin:0 auto;display:flex;gap:10px}
button{font:inherit;font-weight:700;min-height:50px;border-radius:14px;border:1px solid var(--s2);background:var(--s1);color:var(--ink);padding:0 18px}
.main{flex:1;border:0;background:linear-gradient(var(--a),var(--b));color:#0b0b0f}
button:disabled{opacity:.5}:focus-visible{outline:3px solid var(--ink);outline-offset:2px}
</style></head><body><main>
<h1>Mirette</h1><p id="version"></p>
<form id="form"></form>
<h2>Mise à jour sans fil</h2>
<p>Le nom et le mot de passe du partage de connexion de ton iPhone. Dans ses réglages, active « Maximiser la compatibilité ».</p>
<div class="row"><label for="wifi">Nom du partage</label><input id="wifi" maxlength="32" autocomplete="off" autocapitalize="off"></div>
<div class="row"><label for="pass">Mot de passe</label><input id="pass" type="password" maxlength="63" autocomplete="off" placeholder="inchangé"></div>
<p style="margin-top:14px"><button id="maj" type="button">Enregistrer et mettre à jour</button></p>
</main><div class="bar"><div><button class="main" id="save" type="button">Enregistrer</button><button id="quit" type="button">Terminer</button></div>
<p id="say" role="status" style="text-align:center;min-height:1.5em"></p></div>
<script>
const $=i=>document.getElementById(i),say=t=>$("say").textContent=t;
fetch("/config").then(r=>r.json()).then(c=>{
  $("version").textContent="Version "+c.version;$("wifi").value=c.wifi;let g="";
  for(const s of c.reglages){
    if(s.groupe!==g){g=s.groupe;const h=document.createElement("h2");h.textContent=g;$("form").append(h)}
    const row=document.createElement("div"),l=document.createElement("label");row.className="row";l.textContent=s.nom;l.htmlFor=s.cle;row.append(l);
    let e;
    if(s.choix){e=document.createElement("select");s.choix.split("|").forEach((n,i)=>e.add(new Option(n,s.min+i)));e.value=s.valeur;row.append(e)}
    else{const o=document.createElement("output");e=document.createElement("input");e.type="range";e.min=s.min;e.max=s.max;e.value=o.value=s.valeur;e.oninput=()=>o.value=e.value;row.append(e,o)}
    e.id=e.name=s.cle;$("form").append(row)}
}).catch(()=>say("Connexion perdue. Rejoins le Wi-Fi Mirette."));
async function save(){
  const b=new URLSearchParams(new FormData($("form")));b.set("wifi",$("wifi").value);b.set("motdepasse",$("pass").value);
  say("Enregistrement...");
  try{const r=await fetch("/config",{method:"POST",body:b});say(await r.text());return r.ok}catch{say("Connexion perdue. Rejoins le Wi-Fi Mirette.");return false}}
const post=(u,t)=>fetch(u,{method:"POST"}).then(()=>say(t),()=>say(t));
$("save").onclick=save;
$("quit").onclick=()=>post("/quitter","Mirette redémarre, tu peux fermer cette page.");
$("maj").onclick=async()=>{if(await save())post("/maj","Active le partage de connexion : la suite se passe sur l'écran.")};
</script></body></html>)HTML";
