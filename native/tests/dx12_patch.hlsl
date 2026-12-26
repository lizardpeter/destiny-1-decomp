// Synthetic triangle with an interior varying that is zero at every corner.
// A bypassed tessellator cannot produce the green interior.
struct Point { float2 xy : POSITION; };
struct Factors { float edge[3] : SV_TessFactor; float inner : SV_InsideTessFactor; };
struct Vertex { float4 position : SV_Position; float interior : TEXCOORD0; };

Point vs(uint id : SV_VertexID) {
    Point p;
    p.xy = id == 0 ? float2(-0.9, -0.8) : id == 1 ? float2(0, 0.8) : float2(0.9, -0.8);
    return p;
}
Factors constants(InputPatch<Point, 3> points) {
    Factors f;
    f.edge[0] = f.edge[1] = f.edge[2] = f.inner = 4;
    return f;
}
[domain("tri")]
[partitioning("integer")]
[outputtopology("triangle_cw")]
[outputcontrolpoints(3)]
[patchconstantfunc("constants")]
Point hs(InputPatch<Point, 3> points, uint id : SV_OutputControlPointID) {
    return points[id];
}
[domain("tri")]
Vertex ds(Factors f, float3 bary : SV_DomainLocation, const OutputPatch<Point, 3> points) {
    Vertex v;
    v.position = float4(points[0].xy*bary.x + points[1].xy*bary.y + points[2].xy*bary.z, 0.5, 1);
    v.interior = min(bary.x, min(bary.y, bary.z));
    return v;
}
float4 ps(Vertex v) : SV_Target0 {
    return v.interior > 0.1 ? float4(0,1,0,1) : float4(1,0,0,1);
}
