// duelpage.h
// The phone page for the two-board cowboy duel (web.c serves it in the duel
// build). Open http://192.168.4.1 on the LaserTagDuel Wi-Fi.
//
// It asks the board for /duelstate every half second and shows the round's
// progress and result; Start duel requests /duel. The status line format is
// in duel.h (duelStatusLine). The page talks to Board 1, so "this board" is
// the board whose ESP hosts the network.
//
// Keep "</html>" only at the very end: the ESP stops forwarding there.

#ifndef DUELPAGE_H
#define DUELPAGE_H

static const char duelpage[] =
    "<!DOCTYPE html>\n"
    "<html lang=\"en\">\n"
    "<head>\n"
    "<meta charset=\"utf-8\">\n"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
    "<title>Cowboy Duel</title>\n"
    "<style>\n"
    "body{margin:0;min-height:100vh;background:#1c1510;color:#f2e6d2;font:18px/1.4 system-ui,sans-serif;text-align:center}\n"
    "main{max-width:420px;margin:0 auto;padding:28px 18px}\n"
    "h1{margin:0 0 4px;font-size:30px;letter-spacing:.04em}\n"
    ".link{margin:0 0 28px;color:#b9a68a;font-size:15px}\n"
    ".link.ok{color:#8fc98a}\n"
    "button{font:inherit;font-size:24px;font-weight:600;padding:16px 44px;border:0;border-radius:10px;background:#c8642c;color:#fff}\n"
    "button:disabled{opacity:.45}\n"
    ".state{margin:30px 0 6px;font-size:34px;font-weight:700;min-height:44px}\n"
    ".state.draw{color:#ffcf5a}\n"
    ".detail{color:#cdb898;min-height:26px}\n"
    ".round{margin-top:26px;color:#8a7a63;font-size:14px}\n"
    "</style>\n"
    "</head>\n"
    "<body>\n"
    "<main>\n"
    "<h1>Cowboy Duel</h1>\n"
    "<p class=\"link\" id=\"link\">Connecting...</p>\n"
    "<button id=\"go\" type=\"button\">Start duel</button>\n"
    "<div class=\"state\" id=\"state\"></div>\n"
    "<div class=\"detail\" id=\"detail\"></div>\n"
    "<div class=\"round\" id=\"round\"></div>\n"
    "</main>\n"
    "<script>\n"
    "(function(){\n"
    "var $=function(i){return document.getElementById(i)};\n"
    "var WHY=['','got hit','fired too early','swung too early','aimed badly','was too slow'];\n"
    "var busy=false;\n"
    "function show(t){\n"
    " var m=/DL,(\\d+),(\\d+),(\\d+),(\\d+),(\\d+),(\\d+),(\\d+)/.exec(t);\n"
    " if(!m){return}\n"
    " var ph=+m[1],res=+m[2],why=+m[3],shot=+m[4],me=+m[5],link=+m[6],rnd=+m[7],other=3-me;\n"
    " $('link').textContent=link?'Both boards connected':'Waiting for player '+other+'...';\n"
    " $('link').className=link?'link ok':'link';\n"
    " $('go').disabled=(ph==1||ph==2);\n"
    " var s='',d='';\n"
    " if(ph==1){s='Get ready...'}\n"
    " else if(ph==2){s='DRAW!'}\n"
    " else if(ph==3){\n"
    "  if(res==1){s='Player '+me+' wins!';d='Player '+other+' '+(WHY[why]||'lost')}\n"
    "  else if(res==2){s='Player '+other+' wins!';d='Player '+me+' '+(WHY[why]||'lost')}\n"
    "  else if(res==3){s='No winner'}\n"
    "  else if(res==4){s='No link';d='Player '+other+' did not answer'}\n"
    "  if(shot&&res!=4){d+=(d?' \\u00b7 ':'')+'P'+me+' shot '+shot+' ms after DRAW'}\n"
    " }\n"
    " $('state').textContent=s;\n"
    " $('state').className=ph==2?'state draw':'state';\n"
    " $('detail').textContent=d;\n"
    " $('round').textContent=rnd?'Round '+rnd:'';\n"
    "}\n"
    "function ask(path){\n"
    " busy=true;\n"
    " return fetch('/'+path,{cache:'no-store'}).then(function(r){return r.text()})\n"
    "  .then(show).catch(function(){$('link').textContent='Board not responding';$('link').className='link'})\n"
    "  .then(function(){busy=false});\n"
    "}\n"
    "$('go').onclick=function(){$('go').disabled=true;ask('duel')};\n"
    "setInterval(function(){if(!busy)ask('duelstate')},500);\n"
    "ask('duelstate');\n"
    "})();\n"
    "</script>\n"
    "</body>\n"
    "</html>";

#endif
