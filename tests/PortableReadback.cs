using System;
using System.IO;
using System.Collections.Generic;
using UnityEngine;

public static class PortableReadback {
    public static void Verify() {
        var loaded = new List<AssetBundle>();
        var names = new HashSet<string>();
        foreach(var path in File.ReadAllLines("input.txt")) {
            var bundle = AssetBundle.LoadFromFile(path);
            if (!bundle || !names.Add(bundle.name)) throw new InvalidDataException(path);
            loaded.Add(bundle);
            var hair = bundle.LoadAsset<Material>("livehair");
            if (!hair || hair.shader.name != "GakuActors/LiveHair" || !hair.GetTexture("_Area"))
                throw new InvalidDataException("Hair " + path);
            if (hair.GetFloat("_Mode") == 0 && (!hair.GetTexture("_SourceRing") || !hair.GetTexture("_Strands")))
                throw new InvalidDataException("SCSP " + path);
            if (bundle.Contains("liveeye")) {
                var eye = bundle.LoadAsset<Material>("liveeye");
                if (!eye || eye.shader.name != "GakuActors/LiveEye" || !eye.GetTexture("_Highlight"))
                    throw new InvalidDataException("Eye " + path);
            }
            Debug.Log("Loaded surface " + Path.GetFileName(path) + " " + bundle.name);
        }
        Debug.Log("Simultaneous surfaces " + loaded.Count);
        foreach(var bundle in loaded) bundle.Unload(true);
    }
}
