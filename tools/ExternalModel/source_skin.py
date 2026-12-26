import numpy as np


def resolve_skin(h, bone_count, name):
    if h.m_BoneWeights is not None:
        return h.m_BoneIndices, h.m_BoneWeights
    count = len(h.m_Vertices)
    if bone_count == 1:
        return [[0]] * count, [[1.0]] * count
    # Rigid vertices may each select a different bone from the mesh palette.
    indices = np.asarray(h.m_BoneIndices)
    if (not count or indices.shape != (count, 1) or indices.dtype.kind not in 'iu'
            or indices.min() < 0 or indices.max() >= bone_count):
        raise ValueError('Missing multi-bone weights '+name)
    return h.m_BoneIndices, [[1.0]] * count


def restore_scsp_arms(bones, transforms, exported):
    """Keep real, co-located upper arm parents omitted from the skin palette."""
    present = {name for name, _, _ in bones} | set(exported)
    for i, (name, parent, bind) in enumerate(tuple(bones)):
        if name not in ('LeftArm1_rot', 'RightArm1_rot'):
            continue
        arm = name.removesuffix('1_rot')
        if arm in present or parent != arm:
            continue
        child = transforms[i].read()
        v, q, s = child.m_LocalPosition, child.m_LocalRotation, child.m_LocalScale
        if not np.allclose([v.x,v.y,v.z,q.x,q.y,q.z,abs(q.w),s.x,s.y,s.z],
                           [0,0,0,0,0,0,1,1,1,1], atol=1e-5, rtol=0):
            continue
        shoulder = child.m_Father.read().m_Father
        if not shoulder.path_id:
            continue
        upper = shoulder.read().m_GameObject.read().m_Name
        if upper != arm.removesuffix('Arm') + 'Shoulder':
            continue
        # Append an unweighted cluster. Existing vertex indices stay unchanged.
        bones.append((arm, upper, bind))
        present.add(arm)
