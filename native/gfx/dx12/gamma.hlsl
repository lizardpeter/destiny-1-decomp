// Offline DXIL. The input is the completed SDR frame in the device heap.
cbuffer Settings : register(b0, space1) { uint slot; float exponent; int2 origin; float2 scale; }
Texture2D<float4> inputs[] : register(t0);
float4 vertex(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}
float4 pixel(float4 position : SV_Position) : SV_Target {
    if (exponent == 0)
        return inputs[slot].Load(int3((position.xy - origin) * scale, 0));
    float3 color = inputs[slot].Load(int3(position.xy, 0)).rgb;
    return float4(pow(saturate(color), exponent), 1);
}
