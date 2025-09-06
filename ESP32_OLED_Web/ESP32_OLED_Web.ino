#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <math.h>

#define OLED_WIDTH   128
#define OLED_HEIGHT   64
#define OLED_RESET    -1
#define OLED_ADDR     0x3C
#define SDA_PIN       21
#define SCL_PIN       22

// --- WiFi (edit to your network) ---
const char* WIFI_SSID = "INSERT_HERE";
const char* WIFI_PASS = "INSERT_HERE";

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);
WebServer server(80);

// ===================== TEXT ANIMATION STATE =====================
String  currentText = "Hello ESP32!";
uint8_t textSizeAuto = 1;

enum EffectType : uint8_t { EFFECT_INSTANT=0, EFFECT_TYPE, EFFECT_BOUNCE, EFFECT_GLITCH, EFFECT_LETTERS, EFFECT_WORDS };
EffectType currentEffect = EFFECT_TYPE;

bool     animActive     = false;
bool     cancelAnim     = false;
uint32_t animIntervalMs = 400;
uint32_t animLast       = 0;
size_t   idx            = 0;     // generic index for effects
uint8_t  subStep        = 0;     // sub-frame step for bounce/pop
uint8_t  cycles         = 0;     // for glitch
size_t   wordStart      = 0, wordEnd = 0;

const int8_t BOUNCE_OFFS[] = { -14, 6, -3, 1, 0 };
const int8_t POP_OFFS[]    = { -8, 4, -2, 0 };

uint8_t autoTextSizeFor(const String& text){ if(text.length()<=8) return 3; if(text.length()<=12) return 2; return 1; }
size_t  findWordEnd(const String& s, size_t st){ size_t j=st; while(j<s.length() && s[j] != ' ') j++; return j; }

void drawTextAt(int16_t x,int16_t y,const String& s,uint8_t sz,bool wrap=true){
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextWrap(wrap);
  display.setTextSize(sz); display.setCursor(x,y); display.print(s); display.display();
}

// forward declare (startAnimation calls this)
void mgifStop();

void resetAnim(){ animLast=0; idx=0; subStep=0; cycles=0; wordStart=0; wordEnd=findWordEnd(currentText,0); cancelAnim=false; }

void startAnimation(const String& txt, EffectType eff, uint32_t intervalMs){
  currentText   = txt;
  textSizeAuto  = autoTextSizeFor(currentText);
  currentEffect = eff;
  animIntervalMs= intervalMs;
  resetAnim();

  // stop GIF if running
  mgifStop();

  if(eff==EFFECT_INSTANT || intervalMs==0){ drawTextAt(0,0,currentText,textSizeAuto,true); animActive=false; }
  else{
    if(eff==EFFECT_TYPE) drawTextAt(0,0,"",textSizeAuto,true);
    else if(eff==EFFECT_BOUNCE||eff==EFFECT_GLITCH) drawTextAt(0,0,currentText,textSizeAuto,true);
    else display.clearDisplay(), display.display();
    animActive=true;
  }
}

void stepGlitchFrame(bool &phase){
  if(!phase){
    uint8_t* buf = display.getBuffer(); const int pages = OLED_HEIGHT/8;
    for(int k=0;k<3;++k){
      int p=random(0,pages), dx=random(-6,7); if(dx==0) dx=1;
      if(dx>0){ for(int x=OLED_WIDTH-1;x>=dx;--x) buf[p*OLED_WIDTH+x]=buf[p*OLED_WIDTH+(x-dx)];
                for(int x=0;x<dx;++x) buf[p*OLED_WIDTH+x]=(uint8_t)random(0,256); }
      else { int s=-dx;
             for(int x=0;x<OLED_WIDTH-s;++x) buf[p*OLED_WIDTH+x]=buf[p*OLED_WIDTH+(x+s)];
             for(int x=OLED_WIDTH-s;x<OLED_WIDTH;++x) buf[p*OLED_WIDTH+x]=(uint8_t)random(0,256); }
    }
    display.invertDisplay(true); display.display();
  } else {
    display.invertDisplay(false); drawTextAt(0,0,currentText,textSizeAuto,true);
  }
  phase=!phase;
}

// ===================== MGIF STATE (UPLOAD / PLAY / DELETE) =====================
File     gifFile;
bool     gifPlaying    = false;
uint16_t gifFrames     = 0;
uint16_t gifIndex      = 0;
uint32_t gifLast       = 0;
uint16_t gifDelay      = 80;     // ms
size_t   gifDataStart  = 0;      // position after header
const size_t FRAME_BYTES = OLED_WIDTH*(OLED_HEIGHT/8); // 1024
String   currentGifPath = "";

void showText(const String& s){ drawTextAt(0,0,s,1,true); }

bool mgifOpen(const String& path){
  if(gifFile) gifFile.close();
  String p = path; if(!p.startsWith("/")) p = "/" + p;
  gifFile = LittleFS.open(p, "r"); if(!gifFile) return false;

  // header: "MGIF1" + w(2) + h(2) + frames(2)
  char magic[5]; if(gifFile.readBytes(magic,5)!=5 || strncmp(magic,"MGIF1",5)!=0){ gifFile.close(); return false; }
  auto rd16=[&](){ int lo=gifFile.read(), hi=gifFile.read(); if(lo<0||hi<0) return (uint16_t)0; return (uint16_t)(lo | (hi<<8)); };
  uint16_t w=rd16(), h=rd16(), fr=rd16();
  if(w!=OLED_WIDTH || h!=OLED_HEIGHT || fr==0){ gifFile.close(); return false; }

  gifFrames=fr; gifDataStart=gifFile.position(); gifIndex=0; gifLast=0;
  currentGifPath = p;
  return true;
}

bool mgifReadFrame(uint16_t index){
  size_t off = gifDataStart + (size_t)index*(FRAME_BYTES+2);
  if(!gifFile.seek(off)) return false;
  uint8_t* buf = display.getBuffer();
  if(gifFile.read(buf, FRAME_BYTES)!=FRAME_BYTES) return false;
  int lo=gifFile.read(), hi=gifFile.read(); if(lo<0||hi<0) return false;
  gifDelay=(uint16_t)(lo | (hi<<8));
  display.display();
  return true;
}

void mgifStart(const String& path){
  if(!mgifOpen(path)){
    showText(String("Bad MGIF\n")+path);
    gifPlaying=false;
    return;
  }
  gifPlaying=true;
}

void mgifStop(){
  gifPlaying=false;
  if(gifFile) gifFile.close();
  currentGifPath = "";
}

// ===================== HTML UI =====================
String htmlPage(){
  String ip = WiFi.isConnected()? WiFi.localIP().toString(): WiFi.softAPIP().toString();
  String page = R"HTML(
<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 OLED — Text + MGIF</title>
<style>
  body{font-family:system-ui,Arial;margin:24px;max-width:780px}
  .card{border:1px solid #ddd;border-radius:12px;padding:16px;margin:16px 0}
  button,input,select{font-size:1rem;padding:10px;margin-top:8px}
  input[type=text]{width:100%}
  .row{display:flex;gap:8px;flex-wrap:wrap} .row>*{flex:1}
</style></head><body>
<h1>ESP32 → OLED (Text + Upload & Play .mgif)</h1>

<div class="card">
  <h3>Show Text</h3>
  <input id="msg" placeholder="Type something...">
  <div class="row">
    <div>
      <label>Effect</label>
      <select id="effect">
        <option value="instant">instant</option>
        <option value="type" selected>type</option>
        <option value="bounce">bounce</option>
        <option value="glitch">glitch</option>
        <option value="letters">letters</option>
        <option value="words">words</option>
      </select>
    </div>
    <div>
      <label>Step delay (ms)</label>
      <input id="delay" type="number" value="400" min="20" max="2000">
    </div>
  </div>
  <div class="row">
    <button onclick="sendText()">Show Text</button>
    <button onclick="clearScr()">Clear</button>
  </div>
  <div>Current: <span id="cur"></span></div>
  <div>Device IP: )HTML";
  page += ip + R"HTML(</div>
</div>

<div class="card">
  <h3>Upload & Play .mgif</h3>
  <input id="file" type="file" accept=".mgif">
  <div class="row">
    <button onclick="upload()">Upload</button>
    <button onclick="refresh()">Refresh</button>
    <button onclick="stopGif()">Stop</button>
    <button onclick="clearScr()">Clear</button>
  </div>
  <div id="list"></div>
</div>

<script>
async function refresh(){
  const r=await fetch('/list'); const arr=await r.json();
  const el=document.getElementById('list'); el.innerHTML='';
  arr.forEach(p=>{
    const d=document.createElement('div');
    const s=document.createElement('span'); s.textContent=p+' ';
    const playBtn=document.createElement('button'); playBtn.textContent='Play';
    playBtn.onclick=()=>fetch('/play?path='+encodeURIComponent(p));
    const delBtn=document.createElement('button'); delBtn.textContent='Delete';
    delBtn.onclick=async ()=>{
      if(!confirm('Delete '+p+'?')) return;
      await fetch('/delete?path='+encodeURIComponent(p), {method:'POST'});
      refresh();
    };
    d.appendChild(s); d.appendChild(playBtn); d.appendChild(delBtn);
    el.appendChild(d);
  });
  const t=await (await fetch('/text')).text(); document.getElementById('cur').textContent=t;
}
async function sendText(){
  const v=document.getElementById('msg').value||'';
  const e=document.getElementById('effect').value;
  const d=Math.max(20,Math.min(2000, parseInt(document.getElementById('delay').value||400)));
  const qs=new URLSearchParams({text:v,delay:d,effect:e});
  await fetch('/set?'+qs.toString());
  refresh();
}
async function clearScr(){ await fetch('/clear'); }
async function upload(){ const f=document.getElementById('file').files[0]; if(!f) return;
  const fd=new FormData(); fd.append('file', f, f.name);
  await fetch('/upload', {method:'POST', body:fd}); refresh(); }
async function stopGif(){ await fetch('/stop'); }
refresh();
</script>
</body></html>
)HTML";
  return page;
}

// ===================== WIFI =====================
void setupWiFi(){
  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long t0=millis(); while(WiFi.status()!=WL_CONNECTED && millis()-t0<10000) delay(200);
  if(WiFi.status()==WL_CONNECTED){ Serial.print("WiFi: "); Serial.println(WiFi.localIP()); MDNS.begin("esp32-oled"); }
  else { WiFi.mode(WIFI_AP); WiFi.softAP("ESP32-OLED","12345678"); Serial.print("AP IP: "); Serial.println(WiFi.softAPIP()); }
}

// ===================== SETUP =====================
void setup(){
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);
  if(!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)){ Serial.println("SSD1306 init failed"); for(;;) delay(1000); }
  display.clearDisplay(); display.display();
  LittleFS.begin(true);
  setupWiFi();

  server.on("/", HTTP_GET, [&](){ server.send(200,"text/html", htmlPage()); });

  // --- Text control
  server.on("/set", HTTP_GET, [&](){
    if(!server.hasArg("text")) { server.send(400,"text/plain","Missing text"); return; }
    String txt = server.arg("text"); if(txt.length()>64) txt = txt.substring(0,64);
    uint32_t delayMs = server.hasArg("delay")? constrain(server.arg("delay").toInt(),20,2000) : 400;
    EffectType eff = EFFECT_TYPE;
    if(server.hasArg("effect")){
      String e=server.arg("effect"); e.toLowerCase();
      if(e=="instant") eff=EFFECT_INSTANT; else if(e=="type") eff=EFFECT_TYPE; else if(e=="bounce") eff=EFFECT_BOUNCE;
      else if(e=="glitch") eff=EFFECT_GLITCH; else if(e=="letters") eff=EFFECT_LETTERS; else if(e=="words") eff=EFFECT_WORDS;
    }
    startAnimation(txt, eff, delayMs); server.send(200,"text/plain","OK");
  });

  server.on("/clear", HTTP_ANY, [](){ cancelAnim=true; animActive=false; mgifStop(); display.clearDisplay(); display.display(); server.send(200,"text/plain","OK"); });
  server.on("/text",  HTTP_GET, [](){ server.send(200,"text/plain", currentText); });

  // --- MGIF: list, upload, play, stop, delete
  server.on("/list", HTTP_GET, [](){
    String out="["; File root=LittleFS.open("/"); File f; bool first=true;
    while(true){
      f=root.openNextFile(); if(!f) break;
      String n=f.name(); f.close();
      if(!n.endsWith(".mgif")) continue;
      if(!first) out+=','; first=false; out+='\"'+n+'\"';
    }
    out+="]"; server.send(200,"application/json", out);
  });

  server.on("/upload", HTTP_POST, [](){ server.send(200,"text/plain","OK"); }, [](){
    HTTPUpload &up = server.upload(); static File uf; static String path;
    if(up.status==UPLOAD_FILE_START){ path=up.filename; if(!path.startsWith("/")) path="/"+path; uf=LittleFS.open(path,"w"); }
    else if(up.status==UPLOAD_FILE_WRITE){ if(uf) uf.write(up.buf, up.currentSize); }
    else if(up.status==UPLOAD_FILE_END){ if(uf) uf.close(); }
  });

  server.on("/play", HTTP_GET, [](){
    if(!server.hasArg("path")) { server.send(400,"text/plain","path?"); return; }
    String p=server.arg("path"); p.trim(); if(!p.startsWith("/")) p="/"+p;
    mgifStart(p); server.send(200,"text/plain","OK");
  });

  server.on("/stop", HTTP_ANY, [](){ mgifStop(); server.send(200,"text/plain","OK"); });

  server.on("/delete", HTTP_POST, [](){
    if(!server.hasArg("path")) { server.send(400,"text/plain","path?"); return; }
    String p=server.arg("path"); p.trim(); if(!p.startsWith("/")) p="/"+p;

    if (gifPlaying && p == currentGifPath) mgifStop();

    if(!LittleFS.exists(p)) { server.send(404,"text/plain","not found"); return; }
    if(!LittleFS.remove(p)) { server.send(500,"text/plain","delete failed"); return; }
    server.send(200,"text/plain","OK");
  });

  server.onNotFound([](){ server.send(404,"text/plain","Not found"); });
  server.begin();

  drawTextAt(0,0,currentText,1,true);
}

// ===================== LOOP =====================
void loop(){
  server.handleClient();

  // GIF playback has priority
  if(gifPlaying){
    uint32_t now=millis();
    if(gifLast==0 || now-gifLast >= gifDelay){
      gifLast=now;
      if(!mgifReadFrame(gifIndex)){ mgifStop(); return; }
      gifIndex=(gifIndex+1)%gifFrames;
    }
    return;
  }

  if(!animActive || cancelAnim) return;
  uint32_t now=millis(); if(animLast!=0 && now-animLast<animIntervalMs) return; animLast=now;

  switch(currentEffect){
    case EFFECT_TYPE:{
      if(idx<=currentText.length()){ drawTextAt(0,0,currentText.substring(0,idx),textSizeAuto,true); idx++; }
      else animActive=false;
    } break;

    case EFFECT_BOUNCE:{
      if(subStep<sizeof(BOUNCE_OFFS)){ int16_t y=BOUNCE_OFFS[subStep]*(int)textSizeAuto; drawTextAt(0,y,currentText,textSizeAuto,true); subStep++; }
      else animActive=false;
    } break;

    case EFFECT_GLITCH:{
      static bool phase=false; stepGlitchFrame(phase); if(phase==false){ cycles++; if(cycles>=4) animActive=false; }
    } break;

    case EFFECT_LETTERS:{
      const int16_t cw=6*(int)textSizeAuto;
      if(idx>=currentText.length()){ animActive=false; break; }
      char ch=currentText[idx]; int16_t x=idx*cw;
      if(subStep<sizeof(POP_OFFS)){
        display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextWrap(false); display.setTextSize(textSizeAuto);
        display.setCursor(0,0); for(size_t i=0;i<idx;++i) display.print(currentText[i]);
        display.setCursor(x, POP_OFFS[subStep]*(int)textSizeAuto); display.print(ch); display.display();
        subStep++;
      } else {
        subStep=0; idx++;
        display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextWrap(false); display.setTextSize(textSizeAuto);
        display.setCursor(0,0); display.print(currentText.substring(0,idx)); display.display();
      }
    } break;

    case EFFECT_WORDS:{
      const int16_t cw=6*(int)textSizeAuto;
      if(wordStart>=currentText.length()){ animActive=false; break; }
      String w=currentText.substring(wordStart,wordEnd);
      if(subStep<sizeof(POP_OFFS)){
        display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextWrap(false); display.setTextSize(textSizeAuto);
        display.setCursor(0,0); display.print(currentText.substring(0,wordStart));
        int16_t x=(int16_t)(wordStart*cw); display.setCursor(x, POP_OFFS[subStep]*(int)textSizeAuto); display.print(w); display.display();
        subStep++;
      } else {
        subStep=0;
        if(wordEnd<currentText.length() && currentText[wordEnd]==' ') wordStart=wordEnd+1; else wordStart=wordEnd;
        wordEnd=findWordEnd(currentText,wordStart);
        display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextWrap(false); display.setTextSize(textSizeAuto);
        display.setCursor(0,0); display.print(currentText.substring(0,wordStart)); display.display();
      }
    } break;

    default: animActive=false; break;
  }
}
