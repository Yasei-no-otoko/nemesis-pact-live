import Foundation
import RealityKit
import Metal
import simd
import UIKit

/// AURA native board scale from native/geometry/tabletop.h, with a farther
/// Vision Pro placement to keep lower HUD and controls inside the field of view.
enum PactTableGeometry {
    static let width: Float = 1.05
    static let scale = width / 1280
    static let depth = scale * 800
    static let down: Float = 0.23
    static let forward: Float = 1.05
    static let tilt: Float = 25 * .pi / 180

    static func placement(head: simd_float4x4) -> Transform {
        let right = head.columns.0
        let yaw = atan2(-right.z, right.x)
        let rotation = simd_quatf(angle: yaw, axis: [0, 1, 0])
        let origin = SIMD3(head.columns.3.x, head.columns.3.y, head.columns.3.z)
        return Transform(scale: .one, rotation: rotation * simd_quatf(angle:tilt,axis:[1,0,0]),
                         translation: origin + rotation.act([0, -down, -forward]))
    }

    static func uv(_ local: SIMD3<Float>) -> SIMD2<Float> {
        SIMD2(local.x / width + 0.5, local.z / depth + 0.5)
    }

    static func position(_ u: Float, _ v: Float, _ y: Float = 0) -> SIMD3<Float> {
        [(u - 0.5) * width, y, (v - 0.5) * depth]
    }
}

/// Interpolated linear vertex colors and separate alpha. Unlike the old
/// per-face palette, each gradient, glint and soft particle stays continuous.
struct SpatialVertex {
    var x, y, z: Float
    var color:SIMD4<Float>
    var alpha:SIMD2<Float>
    static let linear=(0...255).map { i -> Float in
        let v=Float(i)/255
        return v<=0.04045 ? v/12.92:pow((v+0.055)/1.055,2.4)
    }

    init(_ p:PactVertex,overlay:Bool) {
        x=(p.x-640)*PactTableGeometry.scale
        y=overlay ? 0.001:p.z*PactTableGeometry.scale
        z=(p.y-400)*PactTableGeometry.scale
        let a=Float((p.rgba>>24)&255)/255
        color=SIMD4(Self.linear[Int(p.rgba&255)],Self.linear[Int((p.rgba>>8)&255)],Self.linear[Int((p.rgba>>16)&255)],a)
        alpha=SIMD2(a,0)
    }
    private init(x:Float,y:Float,z:Float,color:SIMD4<Float>) {
        self.x=x;self.y=y;self.z=z;self.color=color;alpha=SIMD2(color.w,0)
    }
    static func lerp(_ a:Self,_ b:Self,_ t:Float)->Self {
        Self(x:a.x+(b.x-a.x)*t,y:a.y+(b.y-a.y)*t,z:a.z+(b.z-a.z)*t,color:a.color+(b.color-a.color)*t)
    }

    /// Clip native triangle edges against the tabletop, as the OpenXR fragment
    /// shader does. Outside triangles don't spill onto the real surroundings.
    static func appendClipped(_ a: Self, _ b: Self, _ c: Self, into output: inout [Self]) {
        let w = PactTableGeometry.width/2, d = PactTableGeometry.depth/2
        func inside(_ v: Self) -> Bool { abs(v.x) <= w && abs(v.z) <= d }
        if inside(a) && inside(b) && inside(c) {
            output.append(a); output.append(b); output.append(c); return
        }
        if [a,b,c].allSatisfy({$0.x < -w}) || [a,b,c].allSatisfy({$0.x > w}) ||
            [a,b,c].allSatisfy({$0.z < -d}) || [a,b,c].allSatisfy({$0.z > d}) { return }
        var poly=[a,b,c]
        for edge in 0..<4 {
            func distance(_ v: Self) -> Float {
                switch edge {case 0: return v.x+w;case 1: return w-v.x;case 2: return v.z+d;default:return d-v.z}
            }
            guard var previous=poly.last else {return}
            var next: [Self]=[];next.reserveCapacity(poly.count+1)
            for current in poly {
                let p=distance(previous), q=distance(current)
                if (p >= 0) != (q >= 0) { next.append(lerp(previous,current,p/(p-q))) }
                if q >= 0 {next.append(current)}
                previous=current
            }
            poly=next
        }
        if poly.count >= 3 {
            for i in 1..<(poly.count-1) {output.append(poly[0]);output.append(poly[i]);output.append(poly[i+1])}
        }
    }
}

/// RealityKit provides the two tracked views and compositor depth. This is a
/// real dynamic 3D mesh, not a video texture or an iPad compatibility window.
@MainActor final class SpatialTriangles {
    let entity = ModelEntity()
    private var mesh: LowLevelMesh?
    private var capacity = 0
    private let overlay: Bool
    private var material:ShaderGraphMaterial?
    init(overlay:Bool) {self.overlay=overlay}
    func prepare() async throws {
        var shader=try await ShaderGraphMaterial(named:"/Pact/InterpolatedRGBA",from:"PactVertexMaterial.usda",in:.main)
        shader.faceCulling = .none
        shader.writesDepth = !overlay
        shader.readsDepth = !overlay
        material=shader
    }
    func update(_ vertices: [SpatialVertex]) throws {
        if vertices.isEmpty { entity.isEnabled=false; return }
        if vertices.count > capacity {
            var n=max(4096,capacity)
            while n<vertices.count {n *= 2}
            guard n<=2_097_152 else {throw NSError(domain:"PactSpatial",code:1,userInfo:[NSLocalizedDescriptionKey:"Spatial geometry exceeds the safety allocation limit"])}
            let descriptor=LowLevelMesh.Descriptor(vertexCapacity:n,vertexAttributes:[
                .init(semantic:.position,format:.float3,offset:0),
                .init(semantic:.color,format:.float4,offset:MemoryLayout<SpatialVertex>.offset(of:\.color)!),
                .init(semantic:.uv0,format:.float2,offset:MemoryLayout<SpatialVertex>.offset(of:\.alpha)!)
            ],vertexLayouts:[.init(bufferIndex:0,bufferStride:MemoryLayout<SpatialVertex>.stride)],
                indexCapacity:n,indexType:.uint32)
            let low=try LowLevelMesh(descriptor:descriptor)
            low.withUnsafeMutableIndices { bytes in
                let indices=bytes.bindMemory(to:UInt32.self)
                for i in 0..<n {indices[i]=UInt32(i)}
            }
            guard let material else {throw NSError(domain:"PactSpatial",code:3)}
            let resource=try MeshResource(from:low)
            entity.model=ModelComponent(mesh:resource,materials:[material])
            if overlay {
                entity.components.set(ModelSortGroupComponent(group:.planarUIAlwaysInFront,order:1))
            }
            mesh=low;capacity=n
        }
        guard let mesh else {return}
        var minP=SIMD3<Float>(repeating:Float.greatestFiniteMagnitude)
        var maxP = -minP
        for p in vertices {let v=SIMD3(p.x,p.y,p.z); minP=simd_min(minP,v);maxP=simd_max(maxP,v)}
        mesh.withUnsafeMutableBytes(bufferIndex:0) { dest in
            vertices.withUnsafeBytes { src in
                dest.baseAddress!.copyMemory(from:src.baseAddress!,byteCount:src.count)
            }
        }
        mesh.parts.replaceAll([.init(indexCount:vertices.count,topology:.triangle,
            bounds:BoundingBox(min:minP-SIMD3(repeating:0.002),max:maxP+SIMD3(repeating:0.002)))])
        entity.isEnabled=true
    }
}
