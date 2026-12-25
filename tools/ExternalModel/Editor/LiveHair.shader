Shader "GakuActors/LiveHair" {
 Properties {
  _SourceRing ("Authored reflection", Cube) = "black" {}
  _Strands ("Noise", 2D) = "white" {}
  _Area ("Source mask", 2D) = "white" {}
  _Mode ("Profile", Float) = 0
  _Strength ("Strength", Float) = 1
  [HideInInspector] _ReflectionBlend ("Source blend", Float) = 2
  _Radius ("Radius", Float) = 0.12
  _CrownAspect ("Vertical reflection aspect", Float) = 1
  _NoiseScale ("Noise scale", Float) = 0.2
  _NoiseBias ("Noise bias", Float) = 0.9
 }
 SubShader {
  Tags { "Queue"="Transparent-10" "RenderType"="Transparent" }
  Pass {
   Tags { "LightMode"="SRPDefaultUnlit" }
   ZWrite Off ZTest LEqual Cull Back
   Blend [_ReflectionBlend] One
   ColorMask RGB
   HLSLPROGRAM
   #pragma vertex vert
   #pragma fragment frag
   #pragma target 4.0
   #include "UnityCG.cginc"
   float4x4 _HeadInverse;
   samplerCUBE _SourceRing;
   sampler2D _Strands, _Area;
   float _Mode, _Strength, _Radius, _NoiseScale, _NoiseBias, _CrownAspect;
   struct Input { float4 pos:POSITION; float3 normal:NORMAL; float2 uv:TEXCOORD0; float2 uv2:TEXCOORD1; };
   struct Output { float4 pos:SV_POSITION; float3 world:TEXCOORD0; float3 normal:TEXCOORD1; float4 uv:TEXCOORD2; };
   Output vert(Input v){
    Output o; o.pos=UnityObjectToClipPos(v.pos);
    o.world=mul(unity_ObjectToWorld,v.pos).xyz;
    o.normal=UnityObjectToWorldNormal(v.normal);
    o.uv=float4(v.uv,v.uv2);return o;
   }
   float4 frag(Output i):SV_Target {
    float3 view=unity_OrthoParams.w>0.5 ? normalize(UNITY_MATRIX_V[2].xyz) : normalize(_WorldSpaceCameraPos.xyz-i.world);
    float3 v=normalize(mul((float3x3)_HeadInverse,view));
    // Includes the mapped source sphere center, in fitted head space.
    float3 p=mul(_HeadInverse,float4(i.world,1)).xyz;
    float3 n=normalize(i.normal);
    float3 rgb=0;
    if(_Mode<0.5){
     // Intersect the camera ray with the original head-space reflection
     // sphere. Sample the imported cubemap, never a screen-space stripe.
     float3 closest=p-v*max(length(p)*0.00006103515625,dot(p,v));
     float3 ray=normalize(closest+v*sqrt(max(0,_Radius*_Radius-dot(closest,closest))));
     ray.xz*=tex2D(_Strands,i.uv.zw).r*_NoiseScale+_NoiseBias;
     ray.y*=_CrownAspect;
     // SCSP adds the ring after shading the albedo. Multiplying by
     // destination colour twice tints the original neutral reflection red.
     rgb=texCUBE(_SourceRing,ray).rgb*tex2D(_Area,i.uv.zw).a;
     return float4(rgb*_Strength,0);
    }else{
     float3 r=normalize(mul((float3x3)_HeadInverse,reflect(-view,n)));
     if(_Mode<1.5){
      float4 spec=tex2D(_Area,float2(.5+.5*r.x,.5+.5*r.y));
      rgb=spec.aaa;
     }else{
      float4 mask=tex2D(_Area,i.uv.xy);
      float power=pow(saturate(dot(r,normalize(float3(.15,.76,.63)))),8);
      float weight=_Mode<2.5?mask.g:mask.b;
      rgb=power*weight;
     }
    }
    return float4(rgb*_Strength*saturate(dot(view,n)*4),0);
   }
   ENDHLSL
  }
 }
}
