using System;
using System.IO;
using UnityEditor;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Experimental.Rendering;

public static class BuildLiveHair {
    static Texture2D Input(string name,bool linear){
        var texture=new Texture2D(2,2,TextureFormat.RGBA32,true,linear);
        if(!texture.LoadImage(File.ReadAllBytes("Inputs/"+name+".png")))
            throw new InvalidDataException(name);
        texture.wrapMode=TextureWrapMode.Clamp;
        AssetDatabase.CreateAsset(texture,"Assets/"+name+".asset");
        return texture;
    }
    public static void Build(){
        var shader=AssetDatabase.LoadAssetAtPath<Shader>("Assets/LiveHair.shader");
        if(!shader||ShaderUtil.ShaderHasError(shader))throw new InvalidDataException("LiveHair");
        var eyeShader=AssetDatabase.LoadAssetAtPath<Shader>("Assets/LiveEye.shader");
        if(!eyeShader||ShaderUtil.ShaderHasError(eyeShader))throw new InvalidDataException("LiveEye");
        var profiles=new[]{"SCSP","MLTD","CGSS","UMA"};
        var builds=new System.Collections.Generic.List<AssetBundleBuild>();
        var outputNames=new System.Collections.Generic.List<string>();
        for(int i=0;i<profiles.Length;i++){
            if(!File.Exists("Inputs/"+profiles[i]+".png"))continue;
            var material=new Material(shader);
            material.SetFloat("_Mode",i);
            material.SetFloat("_ReflectionBlend",(float)(i==0 ? BlendMode.One : BlendMode.DstColor));
            if(i==0){
                byte[] bytes=File.ReadAllBytes("Inputs/ring.dxt");
                var cube=new Cubemap(128,GraphicsFormat.RGBA_DXT1_SRGB,TextureCreationFlags.MipChain);
                cube.wrapMode=TextureWrapMode.Clamp;
                int offset=0;
                for(int face=0;face<6;++face)
                    for(int level=0;level<8;++level){
                        cube.SetPixelData(bytes,level,(CubemapFace)face,offset);
                        int size=Math.Max(1,32>>level);
                        offset+=size*size*8;
                    }
                if(offset!=bytes.Length)throw new InvalidDataException("Cubemap mip layout");
                cube.Apply(false,true);
                AssetDatabase.CreateAsset(cube,"Assets/Ring.asset");
                material.SetTexture("_SourceRing",cube);
                material.SetTexture("_Strands",Input("Noise",false));
                var eye=new Material(eyeShader);
                eye.SetTexture("_Highlight",Input("EyeHigh",false));
                float influence=float.Parse(File.ReadAllText("Inputs/Influence.txt"),System.Globalization.CultureInfo.InvariantCulture);
                if(!(influence>=0 && influence<=1))throw new InvalidDataException("Eye influence");
                eye.SetFloat("_Influence",influence);
                AssetDatabase.CreateAsset(eye,"Assets/LiveEye.mat");
            }
            bool atlas=i==3&&File.Exists("Inputs/IrisGains.txt");
            if(atlas){
                var eye=new Material(eyeShader);
                var gains=new Vector4();
                var values=File.ReadAllLines("Inputs/IrisGains.txt");
                for(int k=0;k<3;k++){
                    gains[k]=float.Parse(values[k],System.Globalization.CultureInfo.InvariantCulture);
                    if(!(gains[k]>=0&&gains[k]<=1))throw new InvalidDataException("Iris gain");
                    eye.SetTexture(k==0?"_Highlight":"_High"+k,Input("Iris"+k,true));
                }
                eye.SetVector("_Gains",gains);
                eye.SetFloat("_Atlas",1f);
                eye.SetFloat("_Test",3f);
                AssetDatabase.CreateAsset(eye,"Assets/UmaIris.mat");
            }
            material.SetTexture("_Area",Input(profiles[i],i!=1));
            string path="Assets/"+profiles[i]+".mat";
            AssetDatabase.CreateAsset(material,path);
            var outputName=profiles[i].ToLowerInvariant()+".hair";
            outputNames.Add(outputName);
            builds.Add(new AssetBundleBuild{assetBundleName=Guid.NewGuid().ToString("N")+"_"+outputName,
                assetNames=atlas?new[]{path,"Assets/UmaIris.mat"}:i==0?new[]{path,"Assets/LiveEye.mat"}:new[]{path},
                addressableNames=(i==0||atlas)?new[]{"livehair","liveeye"}:new[]{"livehair"}});
        }
        AssetDatabase.SaveAssets();
        Directory.CreateDirectory("HairBundles");
        if(builds.Count==0)throw new InvalidDataException("No surface inputs");
        var manifest=BuildPipeline.BuildAssetBundles("HairBundles",builds.ToArray(),
            BuildAssetBundleOptions.ChunkBasedCompression|BuildAssetBundleOptions.StrictMode,
            BuildTarget.StandaloneWindows64);
        if(!manifest||manifest.GetAllAssetBundles().Length!=builds.Count||ShaderUtil.ShaderHasError(shader)||ShaderUtil.ShaderHasError(eyeShader))
            throw new InvalidDataException("Bundle build");
        for(int j=0;j<builds.Count;j++)
            File.Copy("HairBundles/"+builds[j].assetBundleName,"HairBundles/"+outputNames[j],true);
        Debug.Log("LiveHair profiles "+manifest.GetAllAssetBundles().Length);
    }
}
