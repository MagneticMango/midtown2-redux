"""A page for looking through the glass masks of the surface-detail maps and correcting
them by hand. It shows the game's textures: it is served on this machine only
(127.0.0.1) and nothing of it leaves it.

    uv run --no-project --with numpy --with pillow tools/mapreview.py <archive> <mapsdir> [port]

Open http://127.0.0.1:<port>/ (default 8765). Per texture: the day picture, the night
picture, and the day picture with what counts as glass tinted. Drag a box on the day
picture: everything inside is glass (shift-drag: nothing inside is). Click on it:
that colour is glass everywhere in this texture. Shift-click: that colour is not glass.
"ok as shown": the mask shown is right (needed for a texture without a night twin: it
only gets a map once somebody has said so or corrected it). "none": no glass in this
texture. "reset": forget its corrections. They are kept in
<mapsdir>/corrections.json; "write maps" writes all maps. With a classifier
(<mapsdir>/model.npz, tools/maptrain.py) the textures not yet corrected show its mask,
and "to check" lists them, those first where it differs most from the rules."""
import io
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import detailmaps  # noqa: E402
import tex  # noqa: E402

PAGE = """<!doctype html><meta charset="utf-8"><title>Glass masks</title>
<style>
body{font:14px system-ui,sans-serif;background:#1d1f22;color:#ddd;margin:16px}
input,button,select{font:inherit;background:#2c2f34;color:#ddd;border:1px solid #555;border-radius:4px;padding:3px 8px}
.t{display:inline-block;margin:6px;padding:6px;background:#26292e;border-radius:6px;vertical-align:top}
.t img{width:160px;height:160px;image-rendering:pixelated;margin-right:4px;cursor:crosshair}
.t .n{max-width:500px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.c{color:#8fd}
</style>
<p><b>Glass masks</b> &nbsp; name contains <input id=f size=14> &nbsp;
<select id=w><option value=cand>no night twin, may have windows</option><option value=check>to check: classifier and rules differ most</option><option value=twin>with a night twin</option><option value=all>all textures</option><option value=fixed>corrected by hand</option></select>
<button onclick="go(0)">show</button> <button onclick="go(page-1)">&lt;</button> <span id=pg></span> <button onclick="go(page+1)">&gt;</button>
&nbsp; <button onclick="writeMaps()">write maps</button> <span id=st></span></p>
<p><b>Drag a box</b> on the left picture: everything inside is glass, whatever its colour. <b>Shift-drag</b>: nothing inside is glass. Click: that colour is glass everywhere in this texture; shift-click: it is not. Boxes win over colours. Right picture: glass tinted.</p>
<div id=list></div>
<script>
let page=0;
async function go(p){page=Math.max(0,p);const r=await fetch(`/list?f=${encodeURIComponent(f.value)}&w=${w.value}&p=${page}`);const d=await r.json();
 pg.textContent=`${d.from+1}-${d.from+d.names.length} of ${d.total}`;list.innerHTML='';
 for(const n of d.names){const e=document.createElement('div');e.className='t';e.id='t_'+n;
  e.innerHTML=`<div class=n>${n} <span class=c id="c_${n}"></span></div><img draggable=false src="/img?n=${n}&k=day" onmousedown="down(event,'${n}')"><img src="/img?n=${n}&k=night"><img id="o_${n}" src="/img?n=${n}&k=over&t=${Date.now()}"><div><button onclick="setOk('${n}')">ok as shown</button> <button onclick="setNone('${n}')">none</button> <button onclick="reset('${n}')">reset</button></div>`;
  list.appendChild(e);}}
async function post(u,b){const r=await fetch(u,{method:'POST',body:JSON.stringify(b)});return r.json();}
function fresh(n,d){document.getElementById('o_'+n).src=`/img?n=${n}&k=over&t=${Date.now()}`;document.getElementById('c_'+n).textContent=d.note||'';}
let drag=null;const band=document.createElement('div');band.style.cssText='position:fixed;border:1px solid #0ff;background:rgba(0,255,255,.2);pointer-events:none;display:none';document.body.appendChild(band);
function down(ev,n){ev.preventDefault();drag={n:n,b:ev.target.getBoundingClientRect(),x:ev.clientX,y:ev.clientY,not:ev.shiftKey};}
function clampTo(b,x,y){return [Math.min(Math.max(x,b.left),b.right),Math.min(Math.max(y,b.top),b.bottom)];}
window.addEventListener('mousemove',ev=>{if(!drag)return;const [x,y]=clampTo(drag.b,ev.clientX,ev.clientY);
 band.style.display='block';band.style.borderColor=drag.not?'#f66':'#0ff';band.style.left=Math.min(x,drag.x)+'px';band.style.top=Math.min(y,drag.y)+'px';band.style.width=Math.abs(x-drag.x)+'px';band.style.height=Math.abs(y-drag.y)+'px';});
window.addEventListener('mouseup',async ev=>{if(!drag)return;const g=drag;drag=null;band.style.display='none';const b=g.b;const [x,y]=clampTo(b,ev.clientX,ev.clientY);
 const fx=v=>(v-b.left)/b.width,fy=v=>(v-b.top)/b.height;
 if(Math.abs(x-g.x)<4&&Math.abs(y-g.y)<4)fresh(g.n,await post('/click',{name:g.n,x:fx(g.x),y:fy(g.y),not:g.not}));
 else fresh(g.n,await post('/rect',{name:g.n,x0:fx(g.x),y0:fy(g.y),x1:fx(x),y1:fy(y),not:g.not}));});
async function setNone(n){fresh(n,await post('/none',{name:n}));}
async function setOk(n){fresh(n,await post('/ok',{name:n}));}
async function reset(n){fresh(n,await post('/reset',{name:n}));}
async function writeMaps(){st.textContent='writing...';const d=await post('/write',{});st.textContent=`${d.made} maps written`;}
go(0);
</script>"""


class State:
    def __init__(self, archive, mapsdir):
        self.files = tex.textures(archive)
        self.dir = Path(mapsdir)
        self.dir.mkdir(parents=True, exist_ok=True)
        self.corr = detailmaps.load_corrections(self.dir)
        self.names = sorted(n for n in self.files if not n.endswith("_ni"))
        self.model = detailmaps.load_model(self.dir)
        self.base = self.dir / "base"
        self.doubt = None

    def mask(self, name):
        return detailmaps.mask_for(self.files, name, self.corr, None, self.base)

    def keep_base(self, name):
        """Before the first correction of a texture: keep the mask shown (the classifier's),
        so that the corrections stay what they were made on when the classifier changes."""
        if False and name not in self.corr and self.model is not None:  # (the page shows the rules' masks: nothing to keep)
            self.base.mkdir(exist_ok=True)
            np.save(detailmaps.base_path(self.base, name), self.mask(name)[2])

    def doubtful(self):
        """Uncorrected textures with a night twin, those first where classifier and rules differ most."""
        if self.doubt is None:
            d = {}
            for n in self.names:
                if n + "_ni" in self.files and n not in self.corr:
                    rule = detailmaps.mask_for(self.files, n, {})[2]
                    other = detailmaps.mask_for(self.files, n, {}, self.model)[2] if self.model is not None else rule
                    d[n] = float(np.abs(other - rule).mean())
            self.doubt = d
        return sorted((n for n in self.doubt if n not in self.corr), key=lambda n: -self.doubt[n])

    def save(self):
        (self.dir / "corrections.json").write_text(json.dumps(self.corr, indent=1, sort_keys=True))

    def note(self, name):
        c = self.corr.get(name)
        if not c:
            return ""
        return "none" if c.get("none") else "ok as shown" if c.get("ok") and len(c) == 1 else f"+{len(c.get('glass', []))} -{len(c.get('not', []))} boxes {len(c.get('rects', []))}"


def png(rgb):
    """(The files hold the rows bottom first, and the game hands them on like that, as
    compared with what the renderer gets: 116 of 120 the same. Shown the right way up.)"""
    b = io.BytesIO()
    Image.fromarray(np.ascontiguousarray(rgb[::-1]), "RGB").save(b, "PNG")
    return b.getvalue()


def make_handler(st):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def send(self, body, kind="application/json"):
            if not isinstance(body, bytes):
                body = json.dumps(body).encode()
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            u = urlparse(self.path)
            q = {k: v[0] for k, v in parse_qs(u.query).items()}
            if u.path == "/":
                return self.send(PAGE.encode(), "text/html; charset=utf-8")
            if u.path == "/list":
                f, which, p = q.get("f", "").lower(), q.get("w", "twin"), int(q.get("p", 0))
                if which == "cand":
                    cp = st.dir / "candidates.json"
                    cand = json.loads(cp.read_text()) if cp.exists() else {}
                    # building fronts only: the name families that have night twins at all (not roads, cars, plants)
                    fam = {n.split("_")[0] for n in st.names if n + "_ni" in st.files} - {"s", "r", "t"}
                    names = [n for n in sorted(cand, key=lambda n: -cand[n]) if f in n and n in st.files and n not in st.corr and n.split("_")[0] in fam]
                elif which == "check":
                    names = [n for n in st.doubtful() if f in n]
                else:
                    names = [n for n in st.names if f in n and (which == "all" or (which == "twin" and n + "_ni" in st.files) or (which == "fixed" and n in st.corr))]
                per = 30
                p = min(p, max(0, (len(names) - 1) // per))
                return self.send({"total": len(names), "from": p * per, "names": names[p * per:(p + 1) * per]})
            if u.path == "/img" and q.get("n") in st.files:
                day, night, mask = st.mask(q["n"])
                k = q.get("k")
                if k == "night":
                    pic = (night if night is not None else np.zeros_like(day))[:, :, :3]
                elif k == "over":
                    pic = day[:, :, :3].astype(np.float32)
                    m = mask[:, :, None]
                    pic = (pic * (1 - 0.65 * m) + np.array([0, 255, 255], np.float32) * 0.65 * m).astype(np.uint8)
                else:
                    pic = day[:, :, :3]
                return self.send(png(pic), "image/png")
            self.send_response(404)
            self.end_headers()

        def do_POST(self):
            body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0)) or 0) or b"{}")
            name = body.get("name")
            if self.path == "/write":
                made = 0
                for n in sorted(set(x for x in st.names if x + "_ni" in st.files) | set(st.corr)):
                    if n not in st.files:
                        continue
                    day, night, mask = st.mask(n)
                    target = st.dir / f"{n}.pam"
                    if float(mask.mean()) < 0.004:
                        detailmaps.write_none(st.dir, n)
                        continue
                    detailmaps.write_pam(target, detailmaps.detail_map(day, mask))
                    (st.dir / f"{n}.none").unlink(missing_ok=True)
                    made += 1
                return self.send({"made": made})
            if name not in st.files:
                self.send_response(404)
                self.end_headers()
                return
            if self.path == "/rect":
                h, w = tex.decode(st.files[name]).shape[:2]
                xs = sorted((body["x0"], body["x1"]))
                ys = sorted((1.0 - body["y0"], 1.0 - body["y1"]))   # the page shows the rows the other way round
                x0, x1 = max(0, int(round(xs[0] * w))), min(w, int(round(xs[1] * w)))
                y0, y1 = max(0, int(round(ys[0] * h))), min(h, int(round(ys[1] * h)))
                c = st.corr.setdefault(name, {})
                c.pop("none", None)
                if x1 > x0 and y1 > y0:
                    c.setdefault("rects", []).append([x0, y0, x1, y1, 0.0 if body.get("not") else 1.0])
            if self.path in ("/click", "/none"):
                st.keep_base(name)
            if self.path == "/click":
                day = tex.decode(st.files[name])
                h, w = day.shape[:2]
                x, y = min(int(body["x"] * w), w - 1), min(int((1.0 - body["y"]) * h), h - 1)  # the page shows the rows the other way round
                c = st.corr.setdefault(name, {})
                c.pop("none", None)
                c.setdefault("not" if body.get("not") else "glass", []).append([int(v) for v in day[y, x, :3]])
            elif self.path == "/ok":
                st.corr.setdefault(name, {})["ok"] = True
                st.corr[name].pop("none", None)
            elif self.path == "/none":
                st.corr[name] = {"none": True}
            elif self.path == "/reset":
                st.corr.pop(name, None)
                detailmaps.base_path(st.base, name).unlink(missing_ok=True)
            st.save()
            self.send({"note": st.note(name)})

    return H


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    st = State(sys.argv[1], sys.argv[2])
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 8765
    print(f"{len(st.names)} textures; open http://127.0.0.1:{port}/  (this machine only; Ctrl-C to stop)")
    ThreadingHTTPServer(("127.0.0.1", port), make_handler(st)).serve_forever()


if __name__ == "__main__":
    sys.exit(main())
