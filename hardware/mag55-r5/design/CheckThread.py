"""Measure exported right-hand helical crests on the two axial sections 90 degrees apart."""
import json
from pathlib import Path
import sys
import trimesh as tm
import numpy as np

def measure(path, origin):
    m = tm.load_mesh(path)
    z = np.linspace(.025,1.875,3701)
    def turn(ang):
        start = np.stack((24.25*np.cos(ang)*np.ones_like(z),24.25*np.sin(ang)*np.ones_like(z),origin+z),1)
        direction = np.tile([-np.cos(ang),-np.sin(ang),0],(len(start),1))
        loc, idx, _ = m.ray.intersects_location(start,direction,multiple_hits=False)
        assert len(loc)==len(z)
        return np.hypot(loc[:,0],loc[:,1])[idx.argsort()]
    a, b = turn(.1), turn(.1 + np.pi/2)
    result = []
    for arr in [a,b]:
        flag = np.where(arr>=max(a)-.017)[0]
        clusters = np.split(flag,np.where(np.diff(flag)>1)[0]+1)
        result.append(np.array([z[j].mean() for j in clusters if 110<len(j)<340]))
    return result+[float(a.max()*2)]
