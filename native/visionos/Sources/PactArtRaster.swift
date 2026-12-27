import Foundation
import RealityKit
import Metal
import UIKit
import simd

/// Draw the *authored* planar landscape and menu/HUD vertices in exact source
/// order with the same linear sRGB conversion and alpha compositing as 1.4.
/// Only the two planar art layers become dynamic textures; the chassis,
/// ships, crowns, projectiles and other relief still use stereo 3D geometry.
@MainActor final class PactArtRaster {
    let entity=ModelEntity()
    private let width:Int,height:Int,overlay:Bool
    private var color:LowLevelTexture?,alpha:LowLevelTexture?,merged:MTLTexture?
    private static var device:MTLDevice?,queue:MTLCommandQueue?
    private static var drawPipeline:MTLRenderPipelineState?,unpackPipeline:MTLComputePipelineState?
    init(overlay:Bool) {
        self.overlay=overlay;width=overlay ? 2560:2048;height=overlay ? 1600:1280
        entity.name=overlay ? "Live 1.4 interface art":"Live 1.4 landscape art"
    }
    private static let metalSource="""
    #include <metal_stdlib>
    using namespace metal;
    struct GameVertex { packed_float3 position; uchar4 rgba; };
    struct ArtOut { float4 position [[position]]; float4 color; float2 board; };
    vertex ArtOut artVertex(uint i [[vertex_id]],device const GameVertex *v [[buffer(0)]]) {
        float3 p=float3(v[i].position);float4 c=float4(v[i].rgba)/255.;
        ArtOut out;
        out.position=float4(2.*p.x/1280.-1.,1.-2.*p.y/800.,0.,1.);
        out.board=p.xy;
        out.color=float4(select(c.rgb/12.92,pow((c.rgb+.055)/1.055,float3(2.4)),c.rgb>float3(.04045)),c.a);
        return out;
    }
    fragment float4 artFragment(ArtOut in [[stage_in]]) {
        const float2 edge=min(in.board,float2(1280,800)-in.board);
        // Same chamfer as the physical 1.4 instrument case; no translucent
        // title panel or HUD corner can protrude beyond the chassis.
        if(any(edge<5.)||edge.x+edge.y<69.)discard_fragment();
        return in.color;
    }
    kernel void artUnpack(texture2d<float,access::read> merged [[texture(0)]],
        texture2d<float,access::write> color [[texture(1)]],texture2d<float,access::write> opacity [[texture(2)]],
        uint2 gid [[thread_position_in_grid]]) {
        if(gid.x>=merged.get_width()||gid.y>=merged.get_height())return;
        float4 c=merged.read(gid);
        color.write(float4(c.a>.00001 ? c.rgb/c.a:float3(0),1),gid);
        opacity.write(float4(c.a,0,0,1),gid);
    }
    """
    private static func prepareGPU()throws {
        if drawPipeline != nil{return}
        guard let d=MTLCreateSystemDefaultDevice(),let q=d.makeCommandQueue() else{throw NSError(domain:"PactArtRaster",code:1)}
        let lib=try d.makeLibrary(source:metalSource,options:nil)
        let desc=MTLRenderPipelineDescriptor()
        desc.vertexFunction=lib.makeFunction(name:"artVertex");desc.fragmentFunction=lib.makeFunction(name:"artFragment")
        desc.colorAttachments[0].pixelFormat = .rgba16Float
        desc.colorAttachments[0].isBlendingEnabled=true
        desc.colorAttachments[0].rgbBlendOperation = .add;desc.colorAttachments[0].alphaBlendOperation = .add
        desc.colorAttachments[0].sourceRGBBlendFactor = .sourceAlpha
        desc.colorAttachments[0].destinationRGBBlendFactor = .oneMinusSourceAlpha
        desc.colorAttachments[0].sourceAlphaBlendFactor = .one
        desc.colorAttachments[0].destinationAlphaBlendFactor = .oneMinusSourceAlpha
        let p=try d.makeRenderPipelineState(descriptor:desc)
        guard let k=lib.makeFunction(name:"artUnpack") else{throw NSError(domain:"PactArtRaster",code:2)}
        let c=try d.makeComputePipelineState(function:k)
        device=d;queue=q;drawPipeline=p;unpackPipeline=c
    }
    func prepare()throws {
        if color != nil{return}
        try Self.prepareGPU()
        guard let device=Self.device else{throw NSError(domain:"PactArtRaster",code:3)}
        let rgb=try LowLevelTexture(descriptor:.init(pixelFormat:.rgba16Float,width:width,height:height,textureUsage:[.shaderRead,.shaderWrite]))
        let opacity=try LowLevelTexture(descriptor:.init(pixelFormat:.r16Float,width:width,height:height,textureUsage:[.shaderRead,.shaderWrite]))
        let desc=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.rgba16Float,width:width,height:height,mipmapped:false)
        desc.usage=[.renderTarget,.shaderRead];desc.storageMode = .private
        guard let temp=device.makeTexture(descriptor:desc) else{throw NSError(domain:"PactArtRaster",code:4)}
        let rgbResource=try TextureResource(from:rgb),opacityResource=try TextureResource(from:opacity)
        var m=UnlitMaterial(applyPostProcessToneMap:false)
        m.color = .init(tint:.white,texture:.init(rgbResource))
        m.blending = .transparent(opacity:.init(scale:1,texture:.init(opacityResource)))
        m.faceCulling = .none;m.readsDepth = !overlay;m.writesDepth = !overlay
        if !overlay{m.opacityThreshold=0.001}
        var mesh=MeshDescriptor(name:"physical art plane")
        let x=PactTableGeometry.width/2,z=PactTableGeometry.depth/2
        mesh.positions=MeshBuffers.Positions([[-x,0,-z],[x,0,-z],[-x,0,z],[x,0,z]])
        mesh.textureCoordinates=MeshBuffers.TextureCoordinates([[0,1],[1,1],[0,0],[1,0]])
        mesh.primitives = .triangles([0,2,1,1,2,3])
        let resource=try MeshResource.generate(from:[mesh])
        entity.model=ModelComponent(mesh:resource,materials:[m])
        entity.position.y = overlay ? 0.001:-23*PactTableGeometry.scale
        if overlay {entity.components.set(ModelSortGroupComponent(group:.planarUIAlwaysInFront,order:2))}
        color=rgb;alpha=opacity;merged=temp
    }
    func update(_ ptr:UnsafePointer<PactVertex>?,count:Int)throws {
        guard count>0,let ptr else{entity.isEnabled=false;return}
        guard count<2_000_000,let device=Self.device,let queue=Self.queue,let pipeline=Self.drawPipeline,
              let unpack=Self.unpackPipeline,let color,let alpha,let merged,
              let command=queue.makeCommandBuffer(),
              let data=device.makeBuffer(bytes:ptr,length:count*MemoryLayout<PactVertex>.stride,options:.storageModeShared) else{throw NSError(domain:"PactArtRaster",code:5)}
        let pass=MTLRenderPassDescriptor();pass.colorAttachments[0].texture=merged
        pass.colorAttachments[0].loadAction = .clear;pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0)
        guard let render=command.makeRenderCommandEncoder(descriptor:pass) else{throw NSError(domain:"PactArtRaster",code:6)}
        render.setRenderPipelineState(pipeline);render.setVertexBuffer(data,offset:0,index:0)
        render.drawPrimitives(type:.triangle,vertexStart:0,vertexCount:count);render.endEncoding()
        let rgb=color.replace(using:command),opacity=alpha.replace(using:command)
        guard let encoder=command.makeComputeCommandEncoder() else{throw NSError(domain:"PactArtRaster",code:7)}
        encoder.setComputePipelineState(unpack);encoder.setTexture(merged,index:0);encoder.setTexture(rgb,index:1);encoder.setTexture(opacity,index:2)
        encoder.dispatchThreads(MTLSize(width:width,height:height,depth:1),threadsPerThreadgroup:MTLSize(width:16,height:16,depth:1))
        encoder.endEncoding();command.commit()
        entity.isEnabled=true
    }
}
