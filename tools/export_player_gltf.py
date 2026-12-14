#!/usr/bin/env python3
"""
Convert data/media/objects/players/models/fullbody.ase and player.object skeleton
into a spec-compliant Khronos glTF 2.0 binary (.glb) with JOINTS_0, WEIGHTS_0,
TANGENT, and skins[0] matching League-Soccer's HumanoidBase rig.
"""

from __future__ import annotations

import json
import math
import os
import re
import struct
import xml.etree.ElementTree as ET
from typing import Dict, List, Optional, Tuple


REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
ASE_PATH = os.path.join(REPO_ROOT, "data", "media", "objects", "players", "models", "fullbody.ase")
PLAYER_OBJ_PATH = os.path.join(REPO_ROOT, "data", "media", "objects", "players", "player.object")
GLB_OUT_PATH = os.path.join(REPO_ROOT, "data", "media", "objects", "players", "models", "fullbody.glb")


def parse_vec3(s: str) -> Tuple[float, float, float]:
    parts = [float(x.strip()) for x in s.split(",")]
    return (parts[0], parts[1], parts[2])


def axis_angle_deg_to_quat(rot_str: str) -> List[float]:
    parts = [float(x.strip()) for x in rot_str.split(",")]
    angle_deg = parts[0]
    ax, ay, az = parts[1], parts[2], parts[3]
    norm = math.sqrt(ax * ax + ay * ay + az * az)
    if norm < 1e-8 or abs(angle_deg) < 1e-8:
        return [0.0, 0.0, 0.0, 1.0]
    ax /= norm
    ay /= norm
    az /= norm
    half = math.radians(angle_deg) * 0.5
    s = math.sin(half)
    c = math.cos(half)
    return [ax * s, ay * s, az * s, c]


def parse_player_skeleton(path: str) -> List[dict]:
    """Return joints in exact Node::GetNodes(..., true) depth-first pre-order."""
    tree = ET.parse(path)
    root = tree.getroot()
    joints: List[dict] = []

    def walk(elem: ET.Element, parent_idx: int) -> None:
        for child in elem:
            if child.tag == "node":
                idx = len(joints)
                name = child.findtext("name", "").strip()
                pos = parse_vec3(child.findtext("position", "0,0,0"))
                rot_q = axis_angle_deg_to_quat(child.findtext("rotation", "0,0,0,0"))
                node_dict = {
                    "name": name,
                    "translation": [pos[0], pos[1], pos[2]],
                    "rotation": rot_q,
                    "children": [],
                    "_parent": parent_idx,
                }
                joints.append(node_dict)
                if parent_idx >= 0:
                    joints[parent_idx]["children"].append(idx)
                walk(child, idx)

    walk(root, -1)
    for j in joints:
        j.pop("_parent", None)
        if not j["children"]:
            j.pop("children")
    return joints


def normalize3(v: Tuple[float, float, float]) -> Tuple[float, float, float]:
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if l < 1e-10:
        return (0.0, 0.0, 1.0)
    return (v[0] / l, v[1] / l, v[2] / l)


def cross3(a: Tuple[float, float, float], b: Tuple[float, float, float]) -> Tuple[float, float, float]:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def dot3(a: Tuple[float, float, float], b: Tuple[float, float, float]) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def parse_ase(path: str) -> Tuple[List[dict], List[dict]]:
    """Parse materials and geomobjects from 3ds Max ASE file."""
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        lines = f.readlines()

    materials: List[dict] = []
    geomobjects: List[dict] = []

    i = 0
    n = len(lines)

    def next_token(line: str) -> List[str]:
        return line.strip().split()

    while i < n:
        s = lines[i].strip()
        if s.startswith("*MATERIAL_LIST"):
            i += 1
            depth = 1
            cur_mat: Optional[dict] = None
            map_kind = ""
            while i < n and depth > 0:
                l = lines[i].strip()
                depth += l.count("{") - l.count("}")
                if l.startswith("*MATERIAL ") and "{" in l:
                    cur_mat = {
                        "name": f"mat_{len(materials)}",
                        "diffuseTexture": "",
                        "normalTexture": "",
                        "shininess": 0.1,
                        "specularAmount": 0.04,
                    }
                    materials.append(cur_mat)
                    map_kind = ""
                elif cur_mat is not None:
                    if l.startswith("*MATERIAL_NAME"):
                        m = re.search(r'"([^"]+)"', l)
                        if m:
                            cur_mat["name"] = m.group(1)
                    elif l.startswith("*MATERIAL_SHINE "):
                        cur_mat["shininess"] = float(l.split()[1])
                    elif l.startswith("*MATERIAL_SHINESTRENGTH "):
                        cur_mat["specularAmount"] = float(l.split()[1])
                    elif l.startswith("*MAP_DIFFUSE"):
                        map_kind = "diffuse"
                    elif l.startswith("*MAP_BUMP"):
                        map_kind = "bump"
                    elif l.startswith("*BITMAP "):
                        m = re.search(r'"([^"]+)"', l)
                        if m:
                            bmp = m.group(1).replace("\\", "/")
                            if map_kind == "bump":
                                cur_mat["normalTexture"] = bmp
                            elif map_kind == "diffuse":
                                cur_mat["diffuseTexture"] = bmp
                i += 1
            continue

        if s.startswith("*GEOMOBJECT"):
            i += 1
            depth = 1
            geom = {
                "name": "",
                "tm": [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]],
                "vertices": [],
                "faces": [],
                "tverts": [],
                "tfaces": [],
                "cverts": [],
                "cfaces": [],
                "face_vnorms": [],  # 3 normals per face in model space
                "material_ref": 0,
            }
            cur_face_norms: List[Tuple[float, float, float]] = []
            while i < n and depth > 0:
                l = lines[i].strip()
                depth += l.count("{") - l.count("}")
                t = l.split()
                if not t:
                    i += 1
                    continue
                tag = t[0]
                if tag == "*NODE_NAME" and not geom["name"]:
                    m = re.search(r'"([^"]+)"', l)
                    if m:
                        geom["name"] = m.group(1)
                elif tag == "*TM_ROW0":
                    geom["tm"][0] = [float(t[1]), float(t[2]), float(t[3])]
                elif tag == "*TM_ROW1":
                    geom["tm"][1] = [float(t[1]), float(t[2]), float(t[3])]
                elif tag == "*TM_ROW2":
                    geom["tm"][2] = [float(t[1]), float(t[2]), float(t[3])]
                elif tag == "*MESH_VERTEX":
                    geom["vertices"].append((float(t[2]), float(t[3]), float(t[4])))
                elif tag == "*MESH_FACE":
                    # *MESH_FACE 0: A: 0 B: 4 C: 5 ...
                    a = int(t[3])
                    b = int(t[5])
                    c = int(t[7])
                    geom["faces"].append((a, b, c))
                elif tag == "*MESH_TVERT":
                    # ASELoader stores (u, 1.0 - v, 0)
                    geom["tverts"].append((float(t[2]), 1.0 - float(t[3])))
                elif tag == "*MESH_TFACE":
                    geom["tfaces"].append((int(t[2]), int(t[3]), int(t[4])))
                elif tag == "*MESH_VERTCOL":
                    cr = float(round(float(t[2]) * 255.0))
                    cg = float(round(float(t[3]) * 255.0))
                    cb = float(round(float(t[4]) * 255.0))
                    geom["cverts"].append((cr, cg, cb))
                elif tag == "*MESH_CFACE":
                    geom["cfaces"].append((int(t[2]), int(t[3]), int(t[4])))
                elif tag == "*MESH_VERTEXNORMAL":
                    nx_l, ny_l, nz_l = float(t[2]), float(t[3]), float(t[4])
                    tm = geom["tm"]
                    # ASELoader multiplies normal * rotation_matrix (rows TM_ROW0..2):
                    nx = nx_l * tm[0][0] + ny_l * tm[1][0] + nz_l * tm[2][0]
                    ny = nx_l * tm[0][1] + ny_l * tm[1][1] + nz_l * tm[2][1]
                    nz = nx_l * tm[0][2] + ny_l * tm[1][2] + nz_l * tm[2][2]
                    cur_face_norms.append(normalize3((nx, ny, nz)))
                    if len(cur_face_norms) == 3:
                        geom["face_vnorms"].append(tuple(cur_face_norms))
                        cur_face_norms = []
                elif tag == "*MATERIAL_REF":
                    geom["material_ref"] = int(t[1])
                i += 1
            geomobjects.append(geom)
            continue
        i += 1

    return materials, geomobjects


def decode_joint_weights(color: Tuple[float, float, float], num_joints: int) -> Tuple[Tuple[int, int, int, int], Tuple[float, float, float, float]]:
    """Exact replica of HumanoidBase::PrepareFullbodyModel weight decoding (humanoidbase.cpp:391-414)."""
    bones: List[Tuple[int, float]] = []
    total_weight = 0.0
    for c in range(3):
        val = color[c]
        jid = int(math.floor(val * 0.1))
        w = (val - jid * 10.0) / 9.0
        if jid < 0 or jid >= num_joints:
            raise ValueError(f"Decoded jointID {jid} out of bounds [0, {num_joints}) from color {color}")
        bones.append((jid, w))
        total_weight += w

    if total_weight <= 1e-6 or bones[0][1] <= 0.0:
        raise ValueError(f"Invalid bone weights {bones} from color {color}")

    j_out = [0, 0, 0, 0]
    w_out = [0.0, 0.0, 0.0, 0.0]
    slot = 0
    for jid, w in bones:
        if w > 0.01:
            j_out[slot] = jid
            w_out[slot] = w / total_weight
            slot += 1

    # Re-normalize strictly in case small bone filtered out altered sum slightly
    s = sum(w_out)
    if abs(s - 1.0) > 1e-6 and s > 0.0:
        w_out = [x / s for x in w_out]

    return tuple(j_out), tuple(w_out)  # type: ignore[return-value]


def compute_triangle_tangent(
    p0: Tuple[float, float, float],
    p1: Tuple[float, float, float],
    p2: Tuple[float, float, float],
    uv0: Tuple[float, float],
    uv1: Tuple[float, float],
    uv2: Tuple[float, float],
    nrm: Tuple[float, float, float],
) -> Tuple[float, float, float, float]:
    """Match Triangle::CalculateTangents and return glTF vec4 tangent (xyz, w)."""
    e1 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
    e2 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
    e1uv = (uv1[0] - uv0[0], uv1[1] - uv0[1])
    e2uv = (uv2[0] - uv0[0], uv2[1] - uv0[1])
    cp = e1uv[1] * e2uv[0] - e1uv[0] * e2uv[1]
    if abs(cp) > 1e-12:
        mul = 1.0 / cp
        tx = (e1[0] * -e2uv[1] + e2[0] * e1uv[1]) * mul
        ty = (e1[1] * -e2uv[1] + e2[1] * e1uv[1]) * mul
        tz = (e1[2] * -e2uv[1] + e2[2] * e1uv[1]) * mul
        bx = (e1[0] * -e2uv[0] + e2[0] * e1uv[0]) * mul
        by = (e1[1] * -e2uv[0] + e2[1] * e1uv[0]) * mul
        bz = (e1[2] * -e2uv[0] + e2[2] * e1uv[0]) * mul
        t = normalize3((tx, ty, tz))
        b = normalize3((bx, by, bz))
        # Left-handed TBN sign matching Triangle::CalculateTangents -> b = cross(n, t) * w
        d = dot3(cross3(nrm, t), b)
        w = -1.0 if d > 0.0 else 1.0
        return (t[0], t[1], t[2], w)
    return (1.0, 0.0, 0.0, -1.0)


def pad4(buf: bytearray, pad_byte: bytes = b"\x00") -> int:
    rem = len(buf) % 4
    if rem:
        buf.extend(pad_byte * (4 - rem))
    return len(buf)


def build_glb() -> None:
    joint_nodes = parse_player_skeleton(PLAYER_OBJ_PATH)
    num_joints = len(joint_nodes)
    assert num_joints == 13, f"Expected 13 joints in player.object, got {num_joints}"

    materials, geomobjects = parse_ase(ASE_PATH)

    # Build global vertex position -> color lookup (exact match to GetVertexColors in gamedefines.cpp)
    color_coords: Dict[Tuple[float, float, float], Tuple[float, float, float]] = {}
    for g in geomobjects:
        verts = g["vertices"]
        faces = g["faces"]
        cverts = g["cverts"]
        cfaces = g["cfaces"]
        for fi, cf in enumerate(cfaces):
            f = faces[fi]
            for corner in range(3):
                coord = verts[f[corner]]
                col = cverts[cf[corner]]
                if coord not in color_coords:
                    color_coords[coord] = col

    # Group triangles by material_ref
    prims_by_mat: Dict[int, dict] = {}
    for g in geomobjects:
        mref = g["material_ref"]
        if mref not in prims_by_mat:
            prims_by_mat[mref] = {
                "mat_ref": mref,
                "vert_map": {},
                "positions": [],
                "normals": [],
                "texcoords": [],
                "tangents": [],
                "joints": [],
                "weights": [],
                "indices": [],
            }
        prim = prims_by_mat[mref]
        verts = g["vertices"]
        tverts = g["tverts"]
        tfaces = g["tfaces"]
        vnorms = g["face_vnorms"]
        for fi, f in enumerate(g["faces"]):
            tf = tfaces[fi]
            fn = vnorms[fi]
            tri_pos = [verts[f[0]], verts[f[1]], verts[f[2]]]
            tri_uv = [tverts[tf[0]], tverts[tf[1]], tverts[tf[2]]]
            tri_indices = []
            for corner in range(3):
                pos = tri_pos[corner]
                uv = tri_uv[corner]
                nrm = fn[corner]
                tan = compute_triangle_tangent(tri_pos[0], tri_pos[1], tri_pos[2], tri_uv[0], tri_uv[1], tri_uv[2], nrm)
                if pos not in color_coords:
                    raise KeyError(f"Vertex {pos} missing vertex color weight in {g['name']}")
                j4, w4 = decode_joint_weights(color_coords[pos], num_joints)

                key = (
                    pos,
                    (round(uv[0], 5), round(uv[1], 5)),
                    (round(nrm[0], 4), round(nrm[1], 4), round(nrm[2], 4)),
                    j4,
                    tuple(round(x, 4) for x in w4),
                )
                vidx = prim["vert_map"].get(key)
                if vidx is None:
                    vidx = len(prim["positions"])
                    prim["vert_map"][key] = vidx
                    prim["positions"].append(pos)
                    prim["normals"].append(nrm)
                    prim["texcoords"].append(uv)
                    prim["tangents"].append(tan)
                    prim["joints"].append(j4)
                    prim["weights"].append(w4)
                tri_indices.append(vidx)
            prim["indices"].extend(tri_indices)

    # Sort material primitives in deterministic order
    used_mat_refs = sorted(prims_by_mat.keys())
    gltf_mat_map = {mref: idx for idx, mref in enumerate(used_mat_refs)}

    bin_buf = bytearray()
    buffer_views: List[dict] = []
    accessors: List[dict] = []

    def add_view_and_accessor(raw: bytes, target: Optional[int], comp_type: int, acc_type: str, count: int,
                              min_v: Optional[List[float]] = None, max_v: Optional[List[float]] = None) -> int:
        pad4(bin_buf, b"\x00")
        offset = len(bin_buf)
        bin_buf.extend(raw)
        bv_idx = len(buffer_views)
        bv = {"buffer": 0, "byteOffset": offset, "byteLength": len(raw)}
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)

        acc_idx = len(accessors)
        acc = {
            "bufferView": bv_idx,
            "byteOffset": 0,
            "componentType": comp_type,
            "count": count,
            "type": acc_type,
        }
        if min_v is not None and max_v is not None:
            acc["min"] = min_v
            acc["max"] = max_v
        accessors.append(acc)
        return acc_idx

    # Skin inverseBindMatrices (13 identity MAT4 column-major)
    identity_mat = [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]
    ibm_raw = struct.pack(f"<{num_joints * 16}f", *(identity_mat * num_joints))
    ibm_acc = add_view_and_accessor(ibm_raw, None, 5126, "MAT4", num_joints)

    gltf_primitives = []
    total_verts = 0
    total_tris = 0

    for mref in used_mat_refs:
        p = prims_by_mat[mref]
        vcount = len(p["positions"])
        icount = len(p["indices"])
        total_verts += vcount
        total_tris += icount // 3

        pos_min = [min(v[k] for v in p["positions"]) for k in range(3)]
        pos_max = [max(v[k] for v in p["positions"]) for k in range(3)]

        pos_raw = struct.pack(f"<{vcount * 3}f", *(c for v in p["positions"] for c in v))
        nrm_raw = struct.pack(f"<{vcount * 3}f", *(c for v in p["normals"] for c in v))
        uv_raw = struct.pack(f"<{vcount * 2}f", *(c for v in p["texcoords"] for c in v))
        tan_raw = struct.pack(f"<{vcount * 4}f", *(c for v in p["tangents"] for c in v))
        jnt_raw = struct.pack(f"<{vcount * 4}B", *(c for v in p["joints"] for c in v))
        wgt_raw = struct.pack(f"<{vcount * 4}f", *(c for v in p["weights"] for c in v))

        if vcount <= 65535:
            idx_raw = struct.pack(f"<{icount}H", *p["indices"])
            idx_comp = 5123  # UNSIGNED_SHORT
        else:
            idx_raw = struct.pack(f"<{icount}I", *p["indices"])
            idx_comp = 5125  # UNSIGNED_INT

        pos_acc = add_view_and_accessor(pos_raw, 34962, 5126, "VEC3", vcount, pos_min, pos_max)
        nrm_acc = add_view_and_accessor(nrm_raw, 34962, 5126, "VEC3", vcount)
        uv_acc = add_view_and_accessor(uv_raw, 34962, 5126, "VEC2", vcount)
        tan_acc = add_view_and_accessor(tan_raw, 34962, 5126, "VEC4", vcount)
        jnt_acc = add_view_and_accessor(jnt_raw, 34962, 5121, "VEC4", vcount)
        wgt_acc = add_view_and_accessor(wgt_raw, 34962, 5126, "VEC4", vcount)
        idx_acc = add_view_and_accessor(idx_raw, 34963, idx_comp, "SCALAR", icount)

        gltf_primitives.append({
            "attributes": {
                "POSITION": pos_acc,
                "NORMAL": nrm_acc,
                "TEXCOORD_0": uv_acc,
                "TANGENT": tan_acc,
                "JOINTS_0": jnt_acc,
                "WEIGHTS_0": wgt_acc,
            },
            "indices": idx_acc,
            "material": gltf_mat_map[mref],
            "mode": 4,
        })

    pad4(bin_buf, b"\x00")

    gltf_materials = []
    for mref in used_mat_refs:
        m = materials[mref]
        rough = max(0.15, min(1.0, 1.0 - float(m["shininess"]) * 1.5))
        gltf_materials.append({
            "name": m["name"],
            "pbrMetallicRoughness": {
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": 0.0,
                "roughnessFactor": round(rough, 3),
            },
            "extras": {
                "diffuseTexture": m["diffuseTexture"],
                "normalTexture": m["normalTexture"],
                "shininess": float(m["shininess"]),
                "specularAmount": float(m["specularAmount"]),
            },
        })

    mesh_node_idx = len(joint_nodes)
    nodes = list(joint_nodes) + [
        {
            "name": "fullbody",
            "mesh": 0,
            "skin": 0,
        }
    ]

    gltf_doc = {
        "asset": {
            "version": "2.0",
            "generator": "League-Soccer export_player_gltf.py",
        },
        "scene": 0,
        "scenes": [{"name": "PlayerScene", "nodes": [0, mesh_node_idx]}],
        "nodes": nodes,
        "skins": [
            {
                "name": "PlayerRig",
                "joints": list(range(num_joints)),
                "skeleton": 0,
                "inverseBindMatrices": ibm_acc,
            }
        ],
        "meshes": [
            {
                "name": "fullbody",
                "primitives": gltf_primitives,
            }
        ],
        "materials": gltf_materials,
        "buffers": [
            {
                "byteLength": len(bin_buf),
            }
        ],
        "bufferViews": buffer_views,
        "accessors": accessors,
    }

    json_bytes = bytearray(json.dumps(gltf_doc, separators=(",", ":")).encode("utf-8"))
    pad4(json_bytes, b" ")

    total_length = 12 + 8 + len(json_bytes) + 8 + len(bin_buf)
    header = struct.pack("<III", 0x46546C67, 2, total_length)  # "glTF", v2
    json_hdr = struct.pack("<II", len(json_bytes), 0x4E4F534A)  # "JSON"
    bin_hdr = struct.pack("<II", len(bin_buf), 0x004E4942)      # "BIN\0"

    os.makedirs(os.path.dirname(GLB_OUT_PATH), exist_ok=True)
    with open(GLB_OUT_PATH, "wb") as out:
        out.write(header)
        out.write(json_hdr)
        out.write(json_bytes)
        out.write(bin_hdr)
        out.write(bin_buf)

    print(
        f"Exported {GLB_OUT_PATH}: {len(gltf_primitives)} primitives, "
        f"{total_verts} vertices, {total_tris} triangles, {num_joints} skin joints, "
        f"{total_length} bytes."
    )


if __name__ == "__main__":
    build_glb()
