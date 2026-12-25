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
