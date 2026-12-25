using System;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class BuildScspDress {
    public static void Build() {
        var shader = AssetDatabase.LoadAssetAtPath<Shader>("Assets/ScspDress.shader");
        if (!shader || ShaderUtil.ShaderHasError(shader)) throw new InvalidDataException("ScspDress shader");
        var mat = new Material(shader);
        AssetDatabase.CreateAsset(mat, "Assets/Dress.mat");
        AssetDatabase.SaveAssets();
        Directory.CreateDirectory("Output");
        var build = new AssetBundleBuild {
            assetBundleName = "scspdress.bundle",
            assetNames = new[]{"Assets/Dress.mat"},
            addressableNames = new[]{"scspdress"}
        };
        var result = BuildPipeline.BuildAssetBundles("Output", new[]{build},
            BuildAssetBundleOptions.ChunkBasedCompression | BuildAssetBundleOptions.StrictMode,
            BuildTarget.StandaloneWindows64);
        if (!result || ShaderUtil.ShaderHasError(shader)) throw new InvalidDataException("ScspDress build");
    }
}
