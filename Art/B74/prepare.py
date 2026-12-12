"""Combine the high-resolution live export and the straight-ahead pose of the same assembly.
Run with ordinary Python and numpy. Copies no account identifiers or Fusion document links.
"""
import argparse
import json
import numpy as np
from pathlib import Path

def instances(root):
    return json.loads((root / "manifest.json").read_text())["instances"]

def bake(live, straight):
    data, parts = {}, []
    master = {(i["path"],i["body"]):i for i in instances(straight)}
    used = set()
    for root,source in [(live,instances(live)),(straight,[i for i in master.values() if i['id'] in (142,162)])]:
        for item in source:
            key = item["path"],item["body"]
            ref = master.get(key,item)
            idx = ref["id"] if key in master else item["id"]+100
            if idx >= 287 and not item['visible']: continue
            if idx in {34,35,36,37,38,39,40,41,42,47,48,49,50,52,53,54,55,56,57,58,59,63,65,66,67,68,69,70,71,72,73,74,75,124,125,126,128,129,130,131,132,134,168,169,170,171,187}: continue
            m = np.array(ref["matrix"]).reshape(4,4)
            m[:3,3] *= 10
            if idx==16 and 177<m[1,3]<184 and m[2,3]>9: continue
            if idx not in used:
                used.add(idx)
                file = root / f"{item['id']:03}"
                xyz = np.fromfile(file.with_suffix(".xyz"),'<f4').reshape(-1,3)*10
                faces = np.fromfile(file.with_suffix(".tri"),'<i4').reshape(-1,3)
                # Join coincident vertices along the seams of adjacent BRep faces.
                xyz, ids = np.unique(xyz.round(5),axis=0,return_inverse=True)
                faces = ids.ravel()[faces]
                p,q,r = xyz[faces].transpose(1,0,2)
                faces = faces[np.linalg.norm(np.cross(q-p,r-p),axis=1)>.00001]
                data[f"v{idx}"] = xyz
                data[f"f{idx}"] = faces.astype('i4')
            parts.append([idx,item['part'],int(item['path'].split(':')[-1]),m.tolist()])
    assert {142,162,287,288,290,292}.issubset(used)
    data["assembly"] = json.dumps(parts)
    np.savez_compressed(Path(__file__).with_name("B74_cad.npz"),**data)
    print(len(parts),len(used))
if __name__ == "__main__":
    p=argparse.ArgumentParser()
    p.add_argument("live",type=Path)
    p.add_argument("straight",type=Path)
    a=p.parse_args()
    bake(a.live,a.straight)
