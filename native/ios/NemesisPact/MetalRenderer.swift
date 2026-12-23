import Foundation
import MetalKit

enum LaunchFailure: LocalizedError {
    case graphics, storage, game

    var errorDescription: String? {
        let japanese = Bundle.main.preferredLocalizations.first == "ja"
        switch self {
        case .graphics:
            return japanese
                ? "Metalの描画を開始できません。アプリを開き直してください。"
                : "Metal could not start. Please reopen the game."
        case .storage:
            return japanese
                ? "セーブ先を開けません。端末の空き容量を確認してください。"
                : "The save folder is unavailable. Check the device’s free space."
        case .game:
            return japanese
                ? "ゲームを起動できません。アプリを開き直してください。"
                : "The game could not start. Please reopen the app."
        }
    }
}

/// The native triangles are copied once per submitted frame. A slow GPU never blocks touch delivery.
@MainActor
final class MetalRenderer {
    private let queue: MTLCommandQueue
    private let depth: MTLDepthStencilState
    private let pipeline: MTLRenderPipelineState
    private var buffers = [MTLBuffer?](repeating: nil, count: 3)
    private let slots = (0..<3).map { _ in DispatchSemaphore(value: 1) }
    private var slot = 0

    init(view: MTKView) throws {
        guard let device = view.device, let queue = device.makeCommandQueue(),
            let library = device.makeDefaultLibrary(),
            let vertex = library.makeFunction(name: "pactVertex"),
            let fragment = library.makeFunction(name: "pactFragment")
        else {
            throw LaunchFailure.graphics
        }
        self.queue = queue
        view.colorPixelFormat = .bgra8Unorm_srgb
        view.depthStencilPixelFormat = .depth32Float
        #if !targetEnvironment(simulator)
            // Depth is only used within this single pass. Keep it in tile memory on iOS GPUs.
            view.depthStencilStorageMode = .memoryless
        #endif
        view.clearDepth = 1
        view.clearColor = MTLClearColor(red: 0.0022, green: 0.008, blue: 0.014, alpha: 1)
        view.framebufferOnly = true

        let descriptor = MTLRenderPipelineDescriptor()
        descriptor.label = "Nemesis Pact / game and interface"
        descriptor.vertexFunction = vertex
        descriptor.fragmentFunction = fragment
        descriptor.depthAttachmentPixelFormat = view.depthStencilPixelFormat
        guard let color = descriptor.colorAttachments[0] else { throw LaunchFailure.graphics }
        color.pixelFormat = view.colorPixelFormat
        color.isBlendingEnabled = true
        color.sourceRGBBlendFactor = .sourceAlpha
        color.destinationRGBBlendFactor = .oneMinusSourceAlpha
        color.sourceAlphaBlendFactor = .one
        color.destinationAlphaBlendFactor = .oneMinusSourceAlpha

        // A pipeline can fail even when its sample count is advertised. Fall back to single sampling.
        var selected: MTLRenderPipelineState?
        for samples in [4, 2, 1] where device.supportsTextureSampleCount(samples) {
            descriptor.rasterSampleCount = samples
            if let result = try? device.makeRenderPipelineState(descriptor: descriptor) {
                view.sampleCount = samples
                selected = result
                break
            }
        }
        let depthDescriptor = MTLDepthStencilDescriptor()
        depthDescriptor.depthCompareFunction = .lessEqual
        depthDescriptor.isDepthWriteEnabled = true
        guard let chosen = selected, let depth = device.makeDepthStencilState(descriptor: depthDescriptor)
        else { throw LaunchFailure.graphics }
        self.depth = depth
        self.pipeline = chosen
    }

    func draw(_ session: GameSession, in view: MTKView, layout: ArenaLayout) {
        let available = slots[slot]
        guard available.wait(timeout: .now()) == .success else { return }
        var submitted = false
        defer { if !submitted { available.signal() } }
        var count: UInt32 = 0
        guard let source = pact_game_vertices(session.game, &count), count > 0 else { return }
        let bytes = Int(count) * MemoryLayout<PactVertex>.stride
        if (buffers[slot]?.length ?? 0) < bytes {
            let padded = max(65536, bytes + bytes / 4)
            buffers[slot] = view.device?.makeBuffer(length: padded, options: .storageModeShared)
        }
        guard let buffer = buffers[slot] else { return }
        buffer.contents().copyMemory(from: source, byteCount: bytes)

        // Acquire a drawable as late as possible. All early returns release the in-flight slot.
        guard let command = queue.makeCommandBuffer(), let pass = view.currentRenderPassDescriptor,
            let drawable = view.currentDrawable
        else { return }
        pass.depthAttachment.storeAction = .dontCare
        guard let encoder = command.makeRenderCommandEncoder(descriptor: pass) else { return }
        let r = layout.pixels
        encoder.setViewport(
            MTLViewport(
                originX: Double(r.minX), originY: Double(r.minY),
                width: Double(r.width), height: Double(r.height), znear: 0, zfar: 1))
        encoder.setScissorRect(
            MTLScissorRect(
                x: Int(r.minX), y: Int(r.minY),
                width: Int(r.width), height: Int(r.height)))
        encoder.setRenderPipelineState(pipeline)
        encoder.setDepthStencilState(depth)
        encoder.setCullMode(.none)
        encoder.setVertexBuffer(buffer, offset: 0, index: 0)
        var arena = GameSession.geometry
        encoder.setVertexBytes(&arena, length: MemoryLayout<SIMD2<Float>>.stride, index: 1)
        encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: Int(count))
        encoder.endEncoding()
        command.present(drawable)
        command.addCompletedHandler { _ in available.signal() }
        command.commit()
        submitted = true
        slot = (slot + 1) % slots.count
    }

    func releaseUnusedBuffers() {
        // Buffers referenced by an in-flight command are retained by Metal until it completes.
        for index in buffers.indices { buffers[index] = nil }
    }
}
