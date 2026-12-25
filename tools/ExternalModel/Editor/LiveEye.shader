Shader "GakuActors/LiveEye" {
 Properties {
  _High1 ("Secondary",2D)="black"{}
  _High2 ("Wide",2D)="black"{}
  _Gains ("Material gains",Vector)=(1,1,0,0)
  _Atlas ("Iris atlas",Float)=0
  _Test ("Sclera test",Float)=8
  _Highlight ("Source reflection", 2D) = "black" {}
  _Influence ("Source light influence", Range(0,1)) = 1
 }
 SubShader {
  Tags { "Queue"="Transparent-9" "RenderType"="Transparent" }
  Pass {
   Tags { "LightMode"="SRPDefaultUnlit" }
   Stencil { Ref 68 ReadMask 108 Comp [_Test] Pass Keep }
   ZWrite Off ZTest LEqual Cull Off
   Blend SrcAlpha OneMinusSrcAlpha
   ColorMask RGB
   HLSLPROGRAM
   #pragma vertex vert
   #pragma fragment frag
   #include "UnityCG.cginc"
   sampler2D _Highlight;
   sampler2D _High1,_High2;
   float4 _Gains;
   float _Atlas;
   float _Influence;
   struct V { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; };
   V vert(float4 vertex:POSITION,float2 uv:TEXCOORD0) {
    V o; o.pos=UnityObjectToClipPos(vertex); o.uv=uv; return o;
   }
   float4 frag(V i):SV_Target {
    // The original composite already contains the lit share. Restore
    // the light-independent component only, using the moving eye UV.
    if (_Atlas>0.5) {
     float2 uv=frac(i.uv*float2(4,2));
     float3 mask=float3(tex2D(_Highlight,uv).r,tex2D(_High1,uv).r,tex2D(_High2,uv).r);
     float3 a=saturate(mask*_Gains.xyz);
     return float4(1,1,1,1-(1-a.x)*(1-a.y)*(1-a.z));
    }
    float4 h=tex2D(_Highlight,i.uv);
    return float4(h.rgb,h.a*(1-saturate(_Influence)));
   }
   ENDHLSL
  }
 }
}
