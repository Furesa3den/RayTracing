#ifndef SHADER_TUNING_HLSLI
#define SHADER_TUNING_HLSLI

struct CommonLightingTuning
{
    float SpecShininessMin;
    float SpecShininessMax;
    float DielectricF0;
    float FresnelPower;
    
    float ReflectRoughnessMax;
    float ReflectEffectiveMin;
    float ShadowNormalBias;
    float SubCamExposure;
};

struct SkinTuning
{
    float3 ShadowTint;
    float SssStrength;
    
    float3 SssColor;
    float SssShadowKeep;
    
    float LightColorBlend;
    float3 Pad;
};

struct HairTuning
{
    uint UseWorldDown;
    uint StrandAlongV;
    float SpecDiffuseSuppress;
    float DetailFadeLod;
    
    float StrandFreq;
    float StrandFineFreq;
    float StrandBump;
    float StrandAlbedoAmp;
    
    float CrownFadeStart;
    float CrownFadeEnd;
    float JitterFreq;
    float JitterAmp;
    
    float3 Spec1Color;
    float Spec1Shift;
    
    float Spec1Exponent;
    float Spec1Scale;
    float Spec1WhiteBlend;
    float Spec1CelBlend;
    
    float Spec1CelMin;
    float Spec1CelMax;
    float Spec2Shift;
    float Spec2Exponent;
    
    float Spec2Scale;
    float Spec2AlbedoBoost;
    float SpecWrapMin;
    float SpecWrapMax;
    
    float RimPower;
    float RimStrength;
    float RimBacklightMin;
    float RimWrapMin;
    
    float RimAlbedoBoost;
    float RimColorBlend;
    float2 Pad;
};

struct EyeTuning
{
    float LightColorBlend;
    float DiffuseWrap;
    float LightScale;
    float LidShadowStart;
    
    float3 LidShadowTint;
    float LidShadowEnd;
    
    float CatchlightExponent;
    float CatchlightEdgeMin;
    float CatchlightEdgeMax;
    float CatchlightStrength;
    
    float CatchlightColorMix;
    float CatchlightLidAtten;
    float CatchlightMaxLum;
    float Pad;
};

struct ClothTuning
{
    float WeaveFadeEndLod;
    float WeaveBumpStrength;
    float WeaveAlbedoAmp;
    float DelightGamma;
    
    float DelightBlend;
    float SheenRimPower;
    float SheenDarkBase;
    float SheenAlbedoLift;
    
    float SheenTintBlend;
    float AmbientSheenPower;
    float AmbientSheenScale;
    float ShadowBounce;
};

struct MonitorTuning
{
    float LedTexelStep;
    float LedRadius;
    float LedSoftness;
    float LedDarken;
    
    float LedCoreBoost;
    float LedFadeEndLod;
    float LedSnapBlendWidth;
    float ScanlineCount;
    
    float ScanlineStrength;
    float ScanlineFadeEndLod;
    float ScrollSpeed;
    float ScrollWidth;
    
    float ScrollBoost;
    float3 Pad;
};

struct SkyFogTuning
{
    float3 SkyHorizonColor;
    float FogMaxOpacity;
    
    float3 SkyZenithColor;
    float FogSkyHeightMax;
    
    float3 FogColor;
    float FogStartDistance;
    
    float FogDensity;
    float FogHeightBase;
    float FogHeightFalloff;
    float FogHeightDensity;
    
    uint VolFogStepCount;
    float VolFogStartDistance;
    float VolFogMaxDistance;
    float VolFogDensity;
    
    float VolFogExtinctionScale;
    float VolFogScatterStrength;
    float VolFogAnisotropy;
    float VolFogIsoBlend;
    
    float VolFogHeightFalloff;
    float VolFogMinStepLength;
    float2 Pad;
};

cbuffer ShaderTuningCB : register(b1)
{
    CommonLightingTuning g_Common;
    SkinTuning g_Skin;
    HairTuning g_Hair;
    EyeTuning g_Eye;
    ClothTuning g_Cloth;
    MonitorTuning g_Monitor;
    SkyFogTuning g_SkyFog;
};

#endif