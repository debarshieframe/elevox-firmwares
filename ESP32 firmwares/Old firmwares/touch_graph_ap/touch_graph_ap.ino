#include <WiFi.h>
#include <WebServer.h>

const int touchPin1 = 12;
const int touchPin2 = 14;
const int threshold = 8;
const int numSamples = 10;

WebServer server(80);
int v1 = 0, v2 = 0;

const char PAGE[] = R"rawliteral(
<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>Touch</title></head>
<body style="margin:0;font-family:sans-serif;background:#111;color:#eee">
<div id="t" style="padding:8px;height:24px">--</div>
<canvas id="c"></canvas>
<script>
const c=document.getElementById('c'),x=c.getContext('2d'),t=document.getElementById('t');
const N=200,a=[],b=[];
function rs(){c.width=innerWidth;c.height=innerHeight-40;}rs();onresize=rs;
function line(d,col,lo,hi){x.strokeStyle=col;x.beginPath();d.forEach((v,i)=>{const px=i*c.width/(N-1),py=c.height-(v-lo)/(hi-lo)*c.height;i?x.lineTo(px,py):x.moveTo(px,py);});x.stroke();}
async function tick(){
 try{
  const [p,q]=(await (await fetch('/d')).text()).split(',').map(Number);
  a.push(p);b.push(q);if(a.length>N){a.shift();b.shift();}
  t.innerHTML='<span style="color:#f44">P1: '+p+'</span> &nbsp; <span style="color:#4af">P2: '+q+'</span>';
  const all=a.concat(b),lo=Math.min(...all)-2,hi=Math.max(...all)+2;
  x.clearRect(0,0,c.width,c.height);x.lineWidth=2;
  line(a,'#f44',lo,hi);line(b,'#4af',lo,hi);
 }catch(e){}
 setTimeout(tick,100);
}
tick();
</script></body></html>
)rawliteral";

void setup() {
  Serial.begin(115200);
  delay(1000);

  IPAddress ip(192, 168, 5, 1);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
  WiFi.softAP("Elevox-Touch", "");

  server.on("/", []() { server.send(200, "text/html", PAGE); });
  server.on("/d", []() { server.send(200, "text/plain", String(v1) + "," + String(v2)); });
  server.begin();
}

void loop() {
  long sum1 = 0;
  long sum2 = 0;

  for (int i = 0; i < numSamples; i++) {
    sum1 += touchRead(touchPin1);
    delay(2);
    sum2 += touchRead(touchPin2);
    delay(2);
  }

  v1 = sum1 / numSamples;
  v2 = sum2 / numSamples;

  Serial.print("Smoothed Value 1: ");
  Serial.print(v1);
  Serial.print("   Smoothed Value 2: ");
  Serial.println(v2);

  if (v1 < threshold && v2 < threshold) {
    Serial.println(" -> BOTH STABLE DETECTED!");
  }

  server.handleClient();
}
