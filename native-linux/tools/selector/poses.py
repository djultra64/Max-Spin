"""Local player-select portrait rig. Own work by djultra64."""
import math
import struct
from typing import NamedTuple
import numpy as np

from character_formats import parse_figure


class Pose(NamedTuple):
    name: str
    # Body turn and tilt, head turn, pitch and tilt in degrees.
    body: tuple
    head: tuple
    # Local elbow and wrist directions, relative to each shoulder.
    right: tuple
    left: tuple
    # Direction of the racket shaft in the posed hand, or relaxed grip.
    racket: tuple = ()


REST = ((.16, -1, -.04), (-.06, -1, -.19))
HIP = ((.63, -.95, .05), (-.48, -.63, -.61))
EASY = ((.19, -1, -.06), (-.24, -.88, -.42))
READY = ((.25, -.84, -.36), (-.55, .08, -.86))
HIGH = ((.42, -.9, -.23), (-.28, .9, -.5))
LOW = ((.38, -.94, -.21), (-.86, .34, -.56))
POSES = (
    Pose("shoulder", (-12, -2), (9, 7, 2), HIGH, REST, (-.09, .41, 1)),
    Pose("profile", (35, 3), (-28, -4, -5), REST, HIP),
    Pose("return", (-25, 1), (23, -5, 2), READY, EASY, (.46, -.9, -.17)),
    Pose("serve", (23, -3), (-12, 9, 1), EASY, READY),
    Pose("baseline", (-33, -3), (19, 2, 3), REST, EASY),
    Pose("salute", (8, 2), (-12, 4, -4), HIGH, HIP),
    Pose("celebrate", (-11, 3), (18, -6, -3), ((.35,-.83,-.34),(-.51,.65,-.39)), REST),
    Pose("relaxed", (12, -4), (-20, 1, 6), HIP, EASY),
    Pose("focus", (27, 1), (-14, -7, 2), READY, REST, (.18, 1, -.12)),
    Pose("wait", (-22, 2), (9, -3, -2), EASY, HIP),
    Pose("captain", (4, -1), (-2, 7, 0), HIP, HIP),
    Pose("forehand", (-30, -1), (35, 1, -5), LOW, EASY, (-.77, -.64, -.18)),
)


def rotation(axis, degrees):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    r = np.eye(3)
    i, j = (axis + 1) % 3, (axis + 2) % 3
    r[i, i] = r[j, j] = c
    r[i, j], r[j, i] = -s, s
    return r


def aim(source, target):
    """Shortest rotation from a rest-bone axis into a pose direction."""
    a, b = source / np.linalg.norm(source), target / np.linalg.norm(target)
    x, y, z = np.cross(a, b)
    m = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + m + (m @ m) / (1 + a.dot(b))


def pivot(point, rotation):
    matrix = np.eye(4)
    matrix[:3, :3] = rotation
    matrix[:3, 3] = point - rotation @ point
    return matrix


class Rig:
    def __init__(self, fig):
        self.names = parse_figure(fig)
        self.bind = {name: np.array(struct.unpack_from('<3f', fig, 8 + 44*i))
                     for i, name in enumerate(self.names.values())}

    def pose(self, pose):
        bind = self.bind
        yaw, tilt = pose.body
        turn, pitch, roll = pose.head
        body = pivot(bind['B_col_03'], rotation(1, yaw) @ rotation(2, tilt))
        neck = pivot(bind['B_cou'], rotation(1, turn*.42) @ rotation(0, pitch*.5))
        skull = neck @ pivot(bind['B_tête'], rotation(1, turn*.58) @
                             rotation(0, pitch*.5) @ rotation(2, roll))
        result = {}
        for key, name in self.names.items():
            p = bind[name]
            result[key] = body @ (neck if name == 'B_cou' else
                                  skull if p[1] > bind['B_cou'][1]+1 else np.eye(4))
        for suffix, side, arms in (('D', -1, pose.right), ('G', 1, pose.left)):
            def origin(bone):
                return bind['B_'+bone+'_'+suffix]
            shoulder, elbow, wrist = map(origin, ('bras', 'avant_bras', 'poignet'))
            upper = aim(elbow-shoulder, np.array(arms[0])*[side, 1, 1])
            lower = aim(wrist-elbow, np.array(arms[1])*[side, 1, 1])
            humerus = body @ pivot(shoulder, upper)
            forearm = humerus @ pivot(elbow, upper.T @ lower)
            hand = forearm
            if pose.racket and side == -1:
                # Twist the wrist so the handle crosses the palm. Curl each
                # phalanx about its own rest joint before moving the hand.
                hand = forearm @ pivot(wrist, aim(lower.T @ np.array(pose.racket),
                                                  np.array([0.,0.,1.])).T)
                center = wrist + [-8, -3.7, 0]
                grip = np.eye(4)
                grip[:3, :3] = rotation(1, 90) @ rotation(0, 15)
                grip[:3, 3] = center - grip[:3, :3] @ [-87, 151, -3]
            for key, name in self.names.items():
                if name == 'B_bras_'+suffix:
                    result[key] = humerus
                elif name == 'B_avant_bras_'+suffix:
                    result[key] = forearm
                elif name == 'B_poignet_'+suffix or (name.startswith('B_main_') and '_'+suffix in name):
                    joint = hand
                    if ((side==-1 and (pose.racket or pose.name=='celebrate')) or
                        (side==1 and pose.name=='serve')) and name.startswith('B_main_'):
                        prefix = name[:11]
                        for j, angle in enumerate((55, 64, 47), 1):
                            bone = prefix + '_%02d' % j
                            if bone in bind and bone <= name:
                                joint = joint @ pivot(bind[bone], rotation(2, -side*angle))
                    result[key] = joint
                elif 'raquette' in name.lower() and side == -1:
                    result[key] = hand @ grip if pose.racket else forearm
        return result, body @ skull


def stream_data(model, node, fmt):
    stream = node['streams'][fmt]
    count, start, stride = stream['count'], stream['offset'], stream['stride']
    def array(type_, offset, width):
        return np.ndarray((count, width), type_, model, start+offset,
                          (stride, np.dtype(type_).itemsize))
    raw = array('<f4', 0, 8)
    if fmt in (0, 65536):
        return raw, [node['attachment']], None, None
    n = (fmt & 65535) - 13
    weights = array('<f4', 32, n)
    indices = array('<u2', 32+n*4, n+1)
    bones = ['%08x' % entry[0] for entry in node['palette']]
    return raw, bones, indices, np.column_stack([weights, 1-weights.sum(axis=1)])


def skin(stream, transforms):
    raw, keys, indices, weights = stream
    matrices, head = transforms
    palette = np.array([matrices.get(k, head)[:3] for k in keys], dtype=np.float32)
    if indices is None:
        mixed = palette[0][None]
    else:
        mixed = np.einsum('ij,ijkl->ikl', weights, palette[indices])
    out = raw.copy()
    for start in (0, 3):
        out[:, start:start+3] = np.einsum('ijk,ik->ij', mixed[:, :, :3], raw[:, start:start+3])
    out[:, :3] += mixed[:, :, 3]
    return out
