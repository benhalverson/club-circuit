"""Run in Fusion against the open B74.2 assembly. Read geometry only."""
import adsk.core
import json
from pathlib import Path
from array import array

def run(context):
    target = Path(r'__DESTINATION__')
    target.mkdir(exist_ok=True, parents=True)
    doc = adsk.core.Application.get().activeDocument
    assert doc.name.startswith('B74.2 Assembly')
    root = doc.products.itemByProductType('DesignProductType').rootComponent
    cache, items, skip = {}, [], []
    for occ in root.allOccurrences:
        c = occ.component
        for k, body in enumerate(c.bRepBodies):
            key = c.id, k
            if key not in cache:
                size = max(b-a for a,b in zip(body.boundingBox.minPoint.asArray(),body.boundingBox.maxPoint.asArray()))
                if not body.isSolid or size < .4:
                    skip.append([c.name,body.name])
                    continue
                index = len(cache)
                calc = body.meshManager.createMeshCalculator()
                calc.surfaceTolerance = .004 if any(w in c.name.lower() for w in ('body','wing','shell','cassette','aero','bumper')) else .009
                mesh = calc.calculate()
                if not mesh or not mesh.triangleCount:
                    continue
                (target / f'{index:03}.xyz').write_bytes(array('f',mesh.nodeCoordinatesAsFloat).tobytes())
                (target / f'{index:03}.tri').write_bytes(array('i',mesh.nodeIndices).tobytes())
                cache[key]=index
            items.append(dict(id=cache[key],part=c.name,body=body.name,path=occ.fullPathName,
                              matrix=occ.transform2.asArray(),visible=occ.isVisible))
    (target/'manifest.json').write_text(json.dumps(dict(version=doc.dataFile.versionNumber,instances=items,skipped=skip)))
    print(doc.name, doc.dataFile.versionNumber,len(items),len(cache),doc.isModified)
