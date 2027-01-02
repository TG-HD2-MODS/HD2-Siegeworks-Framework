"""Exercise the packer with small, self-contained mods. Run with python3 tests/pack_test.py."""
import contextlib
import io
import json
import shutil
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
import gear
import pack

UNIT = "0x05E4E5C2DB6E44A2"
ROWS = [["StingrayEntityRoot",-1,[0]*3,[0,0,0,1],[1]*3,1],
        ["FbxAxisSystem_ConvertNode",0,[0]*3,[0,0,0,1],[1]*3,1],
        ["0x1245B39C",1,[1,2,3],[0,0,.6,.8],[2,3,4],1],
        ["boss",1,[0]*3,[0,0,0,1],[1]*3,0]]
COLORS = [[128,20,50],[25,150,70],[30,70,180]]


def fixture(path, lod=1, normal=None):
    doc = dict(asset={"version":"2.0"}, bufferViews=[], accessors=[], images=[])
    blob = bytearray()

    def view(data):
        blob.extend(b"\0"*(-len(blob)%4))
        doc["bufferViews"].append(dict(buffer=0,byteOffset=len(blob),byteLength=len(data)))
        blob.extend(data)
        return len(doc["bufferViews"])-1

    def attr(data):
        a = np.array(data,"<f4")
        doc["accessors"].append(dict(bufferView=view(a.tobytes()),componentType=5126,count=len(a),type=f"VEC{a.shape[1]}"))
        return len(doc["accessors"])-1

    uv = [[0,0],[1,0],[1,1],[0,0],[1,1],[0,1]]
    attrs = dict(POSITION=attr([[x,y,0] for x,y in uv]),NORMAL=attr([[0,0,1]]*6),TEXCOORD_0=attr(uv))
    png = np.zeros((16,64,3),"u1")
    for i,color in enumerate(COLORS):
        png[:,i*20:(i+1)*20 if i<2 else 64] = color
    mr = np.zeros_like(png)
    mr[:,:,1] = 150
    mr[:,40:,2] = 255
    for pixels in (png,mr):
        buf = io.BytesIO()
        Image.fromarray(pixels).save(buf,format="PNG")
        doc["images"].append(dict(bufferView=view(buf.getvalue()),mimeType="image/png"))
    if normal: # a normal map of one colour
        buf = io.BytesIO()
        Image.fromarray(np.full((16,64,3),normal,"u1")).save(buf,format="PNG")
        doc["images"].append(dict(bufferView=view(buf.getvalue()),mimeType="image/png"))
    doc.update(textures=[{"source":0},{"source":1}]+([{"source":2}] if normal else []),
               materials=[dict(name="surface",pbrMetallicRoughness=dict(baseColorTexture={"index":0},metallicRoughnessTexture={"index":1})),
                          dict(name="lamp",emissiveFactor=[.5,.2,0])],
               meshes=[dict(primitives=[dict(attributes=attrs,material=m)]) for m in (0,1)],
               nodes=[dict(name="Bone_1245B39C",children=[1],translation=[4,5,6],mesh=0),
                      dict(name="plate.001",mesh=0,translation=[0,2,0]),
                      dict(name=f"boss_lod{lod}_shadow.001",mesh=1)],
               scenes=[dict(nodes=[0,2])],buffers=[{"byteLength":len(blob)}])
    if normal:
        doc["materials"][0]["normalTexture"] = {"index":2}
    pack.write_glb(path,doc,blob)


class PackTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=ROOT)
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.mod = self.root/"mod"
        self.weapon = self.mod/"weapons"/"arm"
        self.weapon.mkdir(parents=True)
        (self.root/"skeletons.json").write_text(json.dumps({UNIT:ROWS}))
        (self.root/"archives.json").write_text(json.dumps({UNIT:["0xAB"]}))
        (self.mod/"hellforge-mod.json").write_text('{"id":"test"}')
        (self.mod/"gear.txt").write_text(f'part arm {UNIT}\n  title "Arm"\nround ball 123\n')
        (self.weapon/"look.txt").write_text("  spins\nzones 8\n")
        fixture(self.weapon/"model.glb")
        self.extra = self.root/"extra"
        gun = self.extra/"gun"
        gun.mkdir(parents=True)
        (gun/"gear.txt").write_text(f"gun gun {UNIT}\n")
        (self.mod/"hellforge-data.json").write_text(json.dumps({"format":1,"patches":[
            {"archives":["0xCD"],"resources":[dict(type="unit",copy=UNIT,name="test/arm")]},
            {"package":"test/common","resources":[]}]}))
        self.out = self.root/"out"
        self.enterContext(patch.object(pack,"TOOLS",self.root))

    def run_pack(self, dest):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            code = pack.main([str(self.mod),str(dest),"--weapons",str(self.extra)])
        return code,err.getvalue()

    def test_model(self):
        self.assertEqual(self.run_pack(self.out),(0,""))
        other = self.root/"again"
        self.assertEqual(self.run_pack(other),(0,""))
        def files(d):
            return {p.relative_to(d):p.read_bytes() for p in d.rglob("*") if p.is_file()}
        self.assertEqual(files(self.out),files(other))
        self.assertFalse((self.out/"weapons").exists())
        self.assertEqual((self.out/"gear.txt").read_text(),f'part arm {UNIT}\n  title "Arm"\n  spins\n  own_look\nround ball 123\ngun gun {UNIT}\n')
        patches = json.loads((self.out/"hellforge-data.json").read_text())["patches"]
        self.assertEqual([p.get("archives") for p in patches],[None,["0xCD"],["0xAB"]])
        resources = patches[1]["resources"]
        self.assertEqual(resources[-1]["animationsFrom"],UNIT)
        (self.root/"animations.json").write_text(json.dumps({UNIT:"0xEE"})) # it plays the clips of another unit
        self.assertEqual(self.run_pack(self.root/"plays"),(0,""))
        self.assertIn('"animationsFrom": "0x00000000000000EE"',(self.root/"plays/hellforge-data.json").read_text())
        doc,blob = pack.read_glb(self.out/"models/arm.glb")
        nodes = doc["nodes"]
        name = nodes[1]["name"]
        self.assertTrue(name.isascii() and name.isalnum())
        self.assertEqual(gear.murmur(name)>>32,0x1245B39C)
        self.assertEqual(nodes[1]["children"],[3])
        self.assertEqual(nodes[2]["children"],[4])
        self.assertEqual([n["name"] for n in nodes[3:]],["arm_2","arm_3_lod1_shadow"])
        prim = doc["meshes"][0]["primitives"][0]
        attrs = prim["attributes"]
        local = pack.accessor(doc,blob,attrs["POSITION"],"VEC3")
        # Reconstruct in game axes using the original joint, independently of the writer.
        def game_axes(p):
            return p[:,[0,2,1]] * [1,-1,1]
        self.assertEqual(nodes[1]["translation"],[1,3,-2])
        self.assertEqual(nodes[1]["rotation"],[0,.6,0,.8])
        self.assertEqual(nodes[1]["scale"],[2,4,3])
        rot = np.array([[.28,-.96,0],[.96,.28,0],[0,0,1]])
        game_pos = (game_axes(local)*[2,3,4]) @ rot.T + [1,2,3]
        np.testing.assert_allclose(game_pos[[0,6]],game_axes(np.array([[4,5,6],[4,7,6]])),atol=1e-5)
        np.testing.assert_array_equal(pack.accessor(doc,blob,attrs["TEXCOORD_2"],"VEC2"),0)
        rows = next(r["lut"]["rows"] for r in resources if "lut" in r)
        masks = np.concatenate([np.array(Image.open(self.out/p)) for p in resources[1]["texture"]],axis=2)
        self.assertTrue(np.isin(masks,[0,255]).all())
        np.testing.assert_array_equal(masks.sum(2),255)
        self.assertEqual(len(rows),3)
        for i,x in enumerate((4,15,28)):
            row = rows[str(masks[3,x].argmax())]
            self.assertEqual(len(row),23)
            self.assertEqual(row["22"],pack.TAIL["metal" if i==2 else "paint"])
            np.testing.assert_allclose(np.square(row["0"][:3])*(.85 if i==2 else .75),
                                       pack.linear(np.array(COLORS[i])/255),atol=1e-5)
        glow = next(r for r in resources if r.get("copy")=="0xF46F727651D7B80B")
        for j,link in enumerate(glow["replace"]):
            path = next(r["texture"] for r in resources if r["name"]==link["to"])
            with Image.open(self.out/path) as pic:
                self.assertEqual(pic.size,(64,64))
                self.assertEqual(pic.info,{})
                pixel = pic.getpixel((0,0))
                if j==0:
                    self.assertEqual(pixel,(128,128,255,128))
                else:
                    self.assertEqual(pixel[0],230 if j==1 else 115)
                    self.assertEqual(pixel[3],255 if j==1 else 0)

    def test_textured(self):
        """`textured` keeps the model's own colours in the buildings' material; lamps stay lamps."""
        (self.weapon/"look.txt").write_text("  spins\ntextured\n")
        fixture(self.weapon/"model.glb",normal=(100,200,255))
        self.assertEqual(self.run_pack(self.out),(0,""))
        resources = [r for p in json.loads((self.out/"hellforge-data.json").read_text())["patches"] for r in p["resources"]]
        solid = next(r for r in resources if r.get("copy")=="0xCCCD68522D7E714E")
        self.assertFalse(any("lut" in r for r in resources))
        self.assertTrue(any(r.get("copy")=="0xF46F727651D7B80B" for r in resources))
        pics = {}
        for slot in ("0xAC652E43","0x756F6FA6","0xCAED6CD6"):
            r = next(r for r in resources if r["name"]==solid["textures"][slot])
            pics[slot] = (r["format"], np.array(Image.open(self.out/r["texture"])))
        form,albedo = pics["0xAC652E43"]
        self.assertEqual((form,albedo.shape),("bc7",(16,64,3)))
        np.testing.assert_allclose(albedo[3,[4,28,50]],COLORS,atol=1) # the source's own sRGB colours
        form,mra = pics["0x756F6FA6"]
        self.assertEqual(form,"bc7")
        np.testing.assert_array_equal(mra[3,4],[0,150,255]) # metal, roughness, occlusion
        np.testing.assert_array_equal(mra[3,50],[255,150,255])
        self.assertEqual(pics["0xCAED6CD6"][0],"bc5")
        np.testing.assert_allclose(pics["0xCAED6CD6"][1][3,4,:2],[100,55],atol=1) # green turned over: the game's points down

    def test_lods(self):
        """`lods` says from which share of the screen each LOD is drawn; without it HellForge takes the weapons' own."""
        model = lambda: next(r for p in json.loads((self.out/"hellforge-data.json").read_text())["patches"]
                             for r in p["resources"] if "model" in r)
        self.assertEqual(self.run_pack(self.out),(0,""))
        self.assertNotIn("lods",model())
        shutil.rmtree(self.out)
        (self.weapon/"look.txt").write_text("  spins\nlods 1 0.08 0.04 0.02\n")
        self.assertEqual(self.run_pack(self.out),(0,""))
        self.assertEqual(model()["lods"],[1,.08,.04,.02])
        shutil.rmtree(self.out)
        (self.weapon/"look.txt").write_text("  spins\nlods 1 0.5 0.5\n")
        status,why = self.run_pack(self.out)
        self.assertEqual(status,1)
        self.assertIn("lods",why)

    def test_bleed(self):
        """An island's colour reaches every texel around it, at any size, and the island itself stays."""
        pixels = np.zeros((7,12,3),np.float32)
        mask = np.zeros((7,12),bool)
        pixels[2:4,3:6], mask[2:4,3:6] = (.5,.25,1), True
        full = pack.bleed(pixels,mask)
        self.assertEqual(full.shape,pixels.shape)
        np.testing.assert_allclose(full,np.broadcast_to([.5,.25,1],pixels.shape),atol=1e-6)
        pixels[0,0], mask[0,0] = (1,1,1), True
        full = pack.bleed(pixels,mask)
        np.testing.assert_allclose(full[mask],pixels[mask])

    def test_joints(self):
        """Joints of our own, one that copies a joint of the base, and a joint of the base in another place."""
        path = self.weapon/"model.glb"
        doc,blob = pack.read_glb(path)
        turn = [0,float(np.sqrt(.5)),0,float(np.sqrt(.5))] # a quarter turn about up
        doc["nodes"] += [dict(name="=boss",translation=[0,7,0]),dict(name="+arm@boss",translation=[1,9,-2],rotation=turn),
                         dict(name="+hand@arm",translation=[1,9,-5],rotation=turn),dict(name="+hand",mesh=0,translation=[1,9,-5]),
                         dict(name="+rod@Bone_1245b39c",translation=[5,5,5],rotation=[0,.6,0,.8]),dict(name="boss",mesh=0,scale=[-1,1,1])]
        doc["scenes"][0]["nodes"] += [3,4,5,6,7,8]
        pack.write_glb(path,doc,blob)
        look = self.weapon/"look.txt"
        look.write_text("copies hand Bone_1245B39C y 2\n")
        self.assertEqual(self.run_pack(self.out),(0,""))
        nodes = {n["name"]:n for n in pack.read_glb(self.out/"models/arm.glb")[0]["nodes"]}
        np.testing.assert_allclose(nodes["boss"]["translation"],[0,7,0],atol=1e-6)
        np.testing.assert_allclose(nodes["arm"]["translation"],[1,2,-2],atol=1e-6)
        np.testing.assert_allclose(nodes["arm"]["rotation"],turn,atol=1e-6)
        np.testing.assert_allclose(nodes["hand"]["translation"],[3,0,0],atol=1e-6)
        np.testing.assert_allclose(nodes["hand"]["rotation"],[0,0,0,1],atol=1e-6)
        # Its parent is stretched 2, 4, 3, and the joint itself is not.
        np.testing.assert_allclose(nodes["rod"]["scale"],[1/2,1/4,1/3],atol=1e-6)
        doc_,blob_ = pack.read_glb(self.out/"models/arm.glb")
        prim = doc_["meshes"][nodes["arm_3"]["mesh"]]["primitives"][0]
        p = pack.accessor(doc_,blob_,prim["attributes"]["POSITION"],"VEC3")[pack.accessor(doc_,blob_,prim["indices"],"SCALAR").ravel()].reshape(-1,3,3)
        self.assertTrue((np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0])[:,2]>0).all()) # mirrored, and still facing out
        # At rest, X Y Z plus SCALE times the mirrored place of the old joint is the place of the new one.
        line = next(line for line in (self.out/"gear.txt").read_text().splitlines() if "copies" in line).split()
        self.assertEqual(line[:5],["copies","hand","0x1245B39C","y","2"])
        np.testing.assert_allclose(np.array(line[5:],float)+2*np.array([1,-2,3]),[3,0,0],atol=1e-5)
        for name,why in (("=nothing","no joint"),("=Bone_1245b39c","clips move"),("+arm@boss","repeated"),("+x@nothing","no parent"),("+x","expected +NAME")):
            doc["nodes"][3]["name"] = name
            pack.write_glb(path,doc,blob)
            code,error = self.run_pack(self.root/"bad")
            self.assertEqual(code,1)
            self.assertIn(why,error)

    def test_missing_joint(self):
        """A gun of our own whose joints got lost in the model."""
        (self.weapon/"look.txt").write_text("jets boss\n")
        self.assertEqual(self.run_pack(self.out),(0,""))
        (self.weapon/"look.txt").write_text("jets nozzle\n")
        code,error = self.run_pack(self.root/"bad")
        self.assertEqual(code,1)
        self.assertIn("jets: the model has no joint nozzle",error)

    def test_refusals(self):
        path = self.weapon/"model.glb"
        data = bytearray(path.read_bytes())
        data[20] = 33
        path.write_bytes(data)
        for problem in ("JSON chunk","missing LOD 1","no matching gear item"):
            code,error = self.run_pack(self.out)
            self.assertEqual(code,1)
            self.assertIn("arm:",error)
            self.assertIn(problem,error)
            self.assertFalse(self.out.exists())
            if problem=="JSON chunk":
                fixture(path,lod=2)
            else:
                (self.mod/"gear.txt").write_text("")


if __name__=="__main__":
    unittest.main()
