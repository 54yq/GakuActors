// Run with -executeMethod ScspDressRender.Check in the isolated dress project.
using System;
using UnityEngine;

public static class ScspDressRender {
    static Material mat;
    static Texture2D tex;
    static void Draw(float z, Color color, byte width=0) {
        tex.SetPixel(0,0,color);
        tex.Apply();
        if(!mat.SetPass(0)) throw new Exception("Missing dress pass");
        var panel=new Mesh();
        panel.vertices=new[]{new Vector3(0,0,z),new Vector3(0,1,z),new Vector3(1,1,z),new Vector3(1,0,z)};
        panel.triangles=new[]{0,1,2,0,2,3};
        var encoded=new Color32(0,0,width,255);
        panel.colors32=new[]{encoded,encoded,encoded,encoded};
        var tangent=new Vector4(1,0,0,1);
        panel.tangents=new[]{tangent,tangent,tangent,tangent};
        panel.RecalculateNormals();
        Graphics.DrawMeshNow(panel,Matrix4x4.identity);
        UnityEngine.Object.DestroyImmediate(panel);
    }
    static Color Sample(float depth, float alpha, float tint, bool rear) {
        GL.Clear(true,true,Color.black);
        mat.SetFloat("_ZWrite",depth);
        mat.SetColor("_MultiplyColor",new Color(tint,tint,tint,1));
        Draw(.8f,new Color(1,0,0,alpha));
        if(rear) Draw(.2f,new Color(0,1,0,.5f));
        return ReadCenter();
    }
    static Color Ink(float alpha,byte encoded) {
        GL.Clear(true,true,Color.white);
        Draw(.8f,new Color(1,0,0,alpha),encoded);
        return ReadCenter();
    }
    static Color ReadCenter() {
        var pixel=new Texture2D(1,1,TextureFormat.RGBA32,false,true);
        pixel.ReadPixels(new Rect(8,8,1,1),0,0);
        pixel.Apply();
        var value=pixel.GetPixel(0,0);
        UnityEngine.Object.DestroyImmediate(pixel);
        return value;
    }
    public static void Check() {
        var bundle=AssetBundle.LoadFromFile("Output/scspdress.bundle");
        mat=new Material(bundle.LoadAsset<Material>("scspdress"));
        if(!mat.shader.isSupported || mat.shader.name!="GakuActors/ScspDress") throw new Exception("Unsupported material");
        if(!mat.HasProperty("_InkScale") || mat.GetFloat("_InkScale")!=0) throw new Exception("Unexpected default dress ink");
        tex=new Texture2D(1,1,TextureFormat.RGBA32,false,true);
        mat.mainTexture=tex;
        mat.SetFloat("_ShadeEffect",0);
        Shader.SetGlobalVector("_MainLightPosition",new Vector4(0,0,-1,0));
        Shader.SetGlobalVector("_MainLightColor",Vector4.one);
        var rt=RenderTexture.GetTemporary(16,16,24,RenderTextureFormat.ARGB32,RenderTextureReadWrite.Linear);
        RenderTexture.active=rt;
        GL.PushMatrix();
        GL.LoadOrtho();
        var single=Sample(1,.5f,1,false);
        var depth=Sample(1,.5f,1,true);
        var blend=Sample(0,.5f,1,true);
        var clear=Sample(1,0,1,true);
        var tint=Sample(1,.5f,.5f,false);
        Shader.SetGlobalVector("_MainLightColor",new Vector4(.6f,.6f,.6f,1));
        var light=Sample(1,.5f,1,false);
        mat.SetFloat("_ZWrite",0);
        mat.SetFloat("_InkScale",.0006f/12);
        mat.SetVector("_InkColor",new Vector4(0,0,1,.5f));
        var empty=Ink(0,12);
        var guarded=Ink(1,0xf0);
        var line=Ink(.5f,0xfc);
        GL.PopMatrix();
        RenderTexture.active=null;
        RenderTexture.ReleaseTemporary(rt);
        Debug.Log($"SCSP render single={single} depth={depth} blend={blend} clear={clear} tint={tint} light={light}");
        Debug.Log($"SCSP ink empty={empty} guarded={guarded} line={line}");
        if(empty.r<.99f || empty.g<.99f || guarded.r<.99f || guarded.g<.99f ||
           Math.Abs(line.r-.75f)>.02f || Math.Abs(line.g-.75f)>.02f || line.b<.99f)
            throw new Exception("SCSP dress outline coverage");
        if(Math.Abs(light.r-.3f)>.02f || Math.Abs(single.r-.5f)>.02f || Math.Abs(depth.r-single.r)>.02f || depth.g>.02f ||
           Math.Abs(blend.r-.25f)>.02f || Math.Abs(blend.g-.5f)>.02f ||
           Math.Abs(clear.g-.5f)>.02f || Math.Abs(tint.r-.25f)>.02f) throw new Exception("SCSP dress depth/alpha");
        bundle.Unload(true);
    }
}
