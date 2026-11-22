"""A page for looking through the glass masks of the surface-detail maps and correcting
them by hand. It shows the game's textures: it is served on this machine only
(127.0.0.1) and nothing of it leaves it.

    uv run --no-project --with numpy --with pillow tools/mapreview.py <archive> <mapsdir> [port]

Open http://127.0.0.1:<port>/ (default 8765). Per texture: the day picture, the night
picture, and the day picture with what counts as glass tinted. Click on the day picture:
that colour is glass everywhere in this texture. Shift-click: that colour is not glass.
"none": no glass in this texture. "reset": forget its corrections. They are kept in
<mapsdir>/corrections.json; "write maps" runs the generator for the textures shown."""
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
<select id=w><option value=twin>with a night twin</option><option value=all>all textures</option><option value=fixed>corrected by hand</option></select>
<button onclick="go(0)">show</button> <button onclick="go(page-1)">&lt;</button> <span id=pg></span> <button onclick="go(page+1)">&gt;</button>
&nbsp; <button onclick="writeMaps()">write maps</button> <span id=st></span></p>
<p>Click on the left picture: that colour is glass in this texture. Shift-click: it is not. Right picture: glass tinted.</p>
<div id=list></div>
<script>
let page=0;
async function go(p){page=Math.max(0,p);const r=await fetch(`/list?f=${encodeURIComponent(f.value)}&w=${w.value}&p=${page}`);const d=await r.json();
 pg.textContent=`${d.from+1}-${d.from+d.names.length} of ${d.total}`;list.innerHTML='';
 for(const n of d.names){const e=document.createElement('div');e.className='t';e.id='t_'+n;
  e.innerHTML=`<div class=n>${n} <span class=c id="c_${n}"></span></div><img src="/img?n=${n}&k=day" onclick="pick(event,'${n}')"><img src="/img?n=${n}&k=night"><img id="o_${n}" src="/img?n=${n}&k=over&t=${Date.now()}"><div><button onclick="setNone('${n}')">none</button> <button onclick="reset('${n}')">reset</button></div>`;
  list.appendChild(e);}}
async function post(u,b){const r=await fetch(u,{method:'POST',body:JSON.stringify(b)});return r.json();}
function fresh(n,d){document.getElementById('o_'+n).src=`/img?n=${n}&k=over&t=${Date.now()}`;document.getElementById('c_'+n).textContent=d.note||'';}
async function pick(ev,n){const im=ev.target,b=im.getBoundingClientRect();
 const d=await post('/click',{name:n,x:(ev.clientX-b.left)/b.width,y:(ev.clientY-b.top)/b.height,not:ev.shiftKey});fresh(n,d);}
async function setNone(n){fresh(n,await post('/none',{name:n}));}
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

    def save(self):
        (self.dir / "corrections.json").write_text(json.dumps(self.corr, indent=1, sort_keys=True))

    def note(self, name):
        c = self.corr.get(name)
        if not c:
            return ""
        return "none" if c.get("none") else f"+{len(c.get('glass', []))} -{len(c.get('not', []))}"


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
                names = [n for n in st.names if f in n and (which == "all" or (which == "twin" and n + "_ni" in st.files) or (which == "fixed" and n in st.corr))]
                per = 30
                p = min(p, max(0, (len(names) - 1) // per))
                return self.send({"total": len(names), "from": p * per, "names": names[p * per:(p + 1) * per]})
            if u.path == "/img" and q.get("n") in st.files:
                day, night, mask = detailmaps.mask_for(st.files, q["n"], st.corr)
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
                    day, night, mask = detailmaps.mask_for(st.files, n, st.corr)
                    target = st.dir / f"{n}.pam"
                    if float(mask.mean()) < 0.004:
                        target.unlink(missing_ok=True)
                        continue
                    detailmaps.write_pam(target, detailmaps.detail_map(day, mask))
                    made += 1
                return self.send({"made": made})
            if name not in st.files:
                self.send_response(404)
                self.end_headers()
                return
            if self.path == "/click":
                day = tex.decode(st.files[name])
                h, w = day.shape[:2]
                x, y = min(int(body["x"] * w), w - 1), min(int((1.0 - body["y"]) * h), h - 1)  # the page shows the rows the other way round
                c = st.corr.setdefault(name, {})
                c.pop("none", None)
                c.setdefault("not" if body.get("not") else "glass", []).append([int(v) for v in day[y, x, :3]])
            elif self.path == "/none":
                st.corr[name] = {"none": True}
            elif self.path == "/reset":
                st.corr.pop(name, None)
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
