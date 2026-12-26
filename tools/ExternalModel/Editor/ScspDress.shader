Shader "GakuActors/ScspDress" {
 Properties {
  _MainTex ("Dress RGBA", 2D) = "white" {}
  _SpecField ("G smoothness B metallic A strength", 2D) = "black" {}
  _HasSpec ("Specular map present", Float) = 0
  _MultiplyColor ("Actor tint", Color) = (1,1,1,1)
  _ZWrite ("Depth write", Float) = 1
  _Cull ("Cull", Float) = 0
  _ShadeEffect ("Shade", Range(0,1)) = 0.3
  _LightInfluence ("Light influence", Range(0,1)) = 1
  _ShadowEdgeSmoothness ("Shadow transition", Float) = 0.05
  _AlphaGain ("Color alpha", Range(0,1)) = 1
  _InkScale ("Outline metres per width level", Float) = 0
  _InkColor ("Source outline tint", Vector) = (0,0,0,0)
 }
 SubShader {
  Tags { "Queue"="Transparent" "RenderType"="Transparent" }
  Pass {
   Tags { "LightMode"="SRPDefaultUnlit" }
   ZWrite [_ZWrite] ZTest LEqual Cull [_Cull]
   Blend SrcAlpha OneMinusSrcAlpha, One One
   CGPROGRAM
   #pragma target 3.0
   #pragma vertex vert
   #pragma fragment frag
   #include "UnityCG.cginc"
   sampler2D _MainTex, _SpecField;
   float4 _MultiplyColor, _MainLightPosition, _MainLightColor;
   float4 _InkColor;
   float _InkScale;
   float _HasSpec, _ShadeEffect, _LightInfluence, _AlphaGain, _ShadowEdgeSmoothness;
   struct V { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; float3 n:TEXCOORD1; float3 view:TEXCOORD2; float ink:TEXCOORD3; };
   V vert(appdata_full v) {
    V o;
    // Only the second material uses the guarded tangent stream. The
    // clothing pass keeps its original positions, shading and depth.
    o.ink=0;
    if(_InkScale>0) {
     o.ink=fmod(floor(v.color.b*255+0.5),16.0);
     v.vertex.xyz+=v.tangent.xyz*(_InkScale*o.ink);
    }
    o.pos=UnityObjectToClipPos(v.vertex);
    o.uv=v.texcoord.xy;
    o.n=UnityObjectToWorldNormal(v.normal);
    o.view=WorldSpaceViewDir(v.vertex);
    return o;
   }
   float4 frag(V i, float side:VFACE):SV_Target {
    float4 c=tex2D(_MainTex,i.uv);
    c.a*=saturate(_AlphaGain);
    // A fully empty texel must never occlude a later panel.
    if(c.a<=0) discard;
    if(_InkScale>0) {
     if(i.ink<=0) discard;
     return float4(_InkColor.rgb,c.a*saturate(_InkColor.a));
    }
    float3 n=normalize(i.n)*(side>=0?1:-1);
    float3 v=normalize(i.view);
    bool lit=dot(_MainLightPosition.xyz,_MainLightPosition.xyz)>0.0001 && any(_MainLightColor.rgb>0);
    float3 l=lit?normalize(_MainLightPosition.xyz):v;
    float3 light=lit?_MainLightColor.rgb:float3(1,1,1);
    float edge=max(0.0001,_ShadowEdgeSmoothness);
    float nl=dot(n,l);
    float shade=1-_ShadeEffect*(1-smoothstep(-edge,edge,nl));
    float3 rgb=c.rgb*shade;
    if(_HasSpec>0.5) {
     float3 s=tex2D(_SpecField,i.uv).gba;
     float3 h=(v+l)*rsqrt(max(dot(v+l,v+l),0.0001));
     float gloss=pow(saturate(dot(n,h)),exp2(1+9*s.x));
     rgb+=lerp(float3(.04,.04,.04),c.rgb,s.y)*s.z*gloss*saturate(nl);
    }
    return float4(lerp(c.rgb,rgb*light*_MultiplyColor.rgb,_LightInfluence),c.a);
   }
   ENDCG
  }
 }
}
