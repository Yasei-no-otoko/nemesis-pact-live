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
    static let down: Float = 0.30
    static let forward: Float = 0.85

    static func placement(head: simd_float4x4) -> Transform {
        let right = head.columns.0
        let yaw = atan2(-right.z, right.x)
        let rotation = simd_quatf(angle: yaw, axis: [0, 1, 0])
        let origin = SIMD3(head.columns.3.x, head.columns.3.y, head.columns.3.z)
        return Transform(scale: .one, rotation: rotation,
                         translation: origin + rotation.act([0, -down, -forward]))
    }

    static func uv(_ local: SIMD3<Float>) -> SIMD2<Float> {
        SIMD2(local.x / width + 0.5, local.z / depth + 0.5)
    }

    static func position(_ u: Float, _ v: Float, _ y: Float = 0) -> SIMD3<Float> {
        [(u - 0.5) * width, y, (v - 0.5) * depth]
    }
}

/// Packed 16-byte vertex matching the native C++ geometry packet; coordinates
/// are converted from arena pixels to actual metres on the horizontal board.
struct SpatialVertex {
    var x, y, z: Float
    var rgba: UInt32
    var uv: SIMD2<Float> = .zero

    init(_ p: PactVertex, overlay: Bool) {
        x = (p.x - 640) * PactTableGeometry.scale
        y = overlay ? 0.001 : p.z * PactTableGeometry.scale
        z = (p.y - 400) * PactTableGeometry.scale
        rgba = p.rgba
    }

    static func lerp(_ a: Self, _ b: Self, _ t: Float) -> Self {
        func channel(_ shift: UInt32) -> UInt32 {
            let a = Float((a.rgba >> shift) & 255), b = Float((b.rgba >> shift) & 255)
            return UInt32(max(0,min(255,(a+(b-a)*t).rounded()))) << shift
        }
        return Self(x: a.x+(b.x-a.x)*t, y: a.y+(b.y-a.y)*t,
                    z: a.z+(b.z-a.z)*t, rgba: channel(0)|channel(8)|channel(16)|channel(24))
    }
    private init(x: Float, y: Float, z: Float, rgba: UInt32) {
        self.x=x; self.y=y; self.z=z; self.rgba=rgba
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
    private static var palette:TextureResource?
    init(overlay: Bool) { self.overlay=overlay }

    private static func colorPalette() throws ->TextureResource {
        if let palette {return palette}
        let width=512,height=1024
        var rgba=[UInt8](repeating:0,count:width*height*4)
        for i in 0..<(width*height) {
            rgba[4*i]=UInt8(((i>>14)&31)*255/31)
            rgba[4*i+1]=UInt8(((i>>9)&31)*255/31)
            rgba[4*i+2]=UInt8(((i>>4)&31)*255/31)
            rgba[4*i+3]=UInt8((i&15)*17)
        }
        guard let provider=CGDataProvider(data:Data(rgba) as CFData),
              let image=CGImage(width:width,height:height,bitsPerComponent:8,bitsPerPixel:32,bytesPerRow:width*4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGBitmapInfo(rawValue:CGImageAlphaInfo.last.rawValue),provider:provider,decode:nil,shouldInterpolate:false,intent:.defaultIntent) else {throw NSError(domain:"PactSpatial",code:3)}
        let t=try TextureResource.generate(from:image,options:.init(semantic:.color)); palette=t;return t
    }
    func update(_ vertices: [SpatialVertex]) throws {
        if vertices.isEmpty { entity.isEnabled=false; return }
        if vertices.count > capacity {
            var n=max(4096,capacity)
            while n<vertices.count {n *= 2}
            guard n<=2_097_152 else {throw NSError(domain:"PactSpatial",code:1,userInfo:[NSLocalizedDescriptionKey:"Spatial geometry exceeds the safety allocation limit"])}
            let descriptor=LowLevelMesh.Descriptor(vertexCapacity:n,vertexAttributes:[
                .init(semantic:.position,format:.float3,offset:0),
                .init(semantic:.uv0,format:.float2,offset:MemoryLayout<SpatialVertex>.offset(of:\.uv)!)
            ],vertexLayouts:[.init(bufferIndex:0,bufferStride:MemoryLayout<SpatialVertex>.stride)],
                indexCapacity:n,indexType:.uint32)
            let low=try LowLevelMesh(descriptor:descriptor)
            low.withUnsafeMutableIndices { bytes in
                let indices=bytes.bindMemory(to:UInt32.self)
                for i in 0..<n {indices[i]=UInt32(i)}
            }
            var material=UnlitMaterial(applyPostProcessToneMap:false)
            material.faceCulling = .none
            material.color = .init(tint:.white,texture:.init(try Self.colorPalette()))
            material.blending = .transparent(opacity:.init(floatLiteral:1))
            material.writesDepth = !overlay
            material.readsDepth = !overlay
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
        // RealityKit built-in unlit shaders do not consume vertex color.
        // Palette sampling at a constant texel per triangle retains flat native
        // art colors and uses the average for the few gradient triangles.
        mesh.withUnsafeMutableBytes(bufferIndex:0) { dest in
            let target=dest.bindMemory(to:SpatialVertex.self)
            for i in stride(from:0,to:vertices.count-2,by:3) {
                let a=vertices[i].rgba,b=vertices[i+1].rgba,c=vertices[i+2].rgba
                func channel(_ shift: UInt32,_ divisor: UInt32)->Int {
                    let v=((a>>shift)&255)+((b>>shift)&255)+((c>>shift)&255)
                    return Int(v/divisor)
                }
                let r=channel(0,24),g=channel(8,24),b0=channel(16,24),alpha=channel(24,48)
                let key=(r<<14)|(g<<9)|(b0<<4)|alpha
                let uv=SIMD2<Float>((Float(key%512)+0.5)/512,1-(Float(key/512)+0.5)/1024)
                for j in i..<(i+3) {var v=vertices[j];v.uv=uv;target[j]=v}
            }
        }
        mesh.parts.replaceAll([.init(indexCount:vertices.count,topology:.triangle,
            bounds:BoundingBox(min:minP-SIMD3(repeating:0.002),max:maxP+SIMD3(repeating:0.002)))])
        entity.isEnabled=true
    }
}
