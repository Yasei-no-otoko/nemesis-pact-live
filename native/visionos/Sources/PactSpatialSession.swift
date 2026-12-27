import Foundation
import SwiftUI
import RealityKit
import ARKit
import QuartzCore
import AVFoundation
import OSLog
import simd
import UIKit

@MainActor final class PactSpatialSession: ObservableObject {
    private let log=Logger(subsystem:"net.nemesispact.nativegame.vision",category:"Tabletop")
    let root=Entity()
    let table=Entity()
    let elements=Entity()
    let floorHit=Entity()
    private var trackingSession:ARKitSession?
    private var tracking:WorldTrackingProvider?
    private var trackingTask:Task<Void,Never>?
    private var pendingRecenter=true
    private let world=SpatialTriangles(overlay:false), landscape=PactArtRaster(overlay:false), overlay=PactArtRaster(overlay:true)
    private var game: OpaquePointer?
    private weak var controlsEntity:Entity?
    private var updateSubscription: EventSubscription?
    private var vertexWorld=[SpatialVertex](), vertexUI=[PactVertex]()
    private var buttonMap=[UInt32:ButtonTarget]()
    private var buttonEntities=[UInt32:ModelEntity]()
    private var touches=[SpatialEventCollection.Event.ID:Pinch]()
    private var wasCombat=false
    private var frame=0
    private var active=false
    @Published private(set) var anchorState="Placing tabletop…"
    @Published var error:String?
    @Published var requestedExit=false
    struct ButtonTarget:Equatable {
        let id:UInt32, label:String
        let rect:SIMD4<Float> // x,y,w,h normalized
    }
    enum Role {case button(UInt32), steer, aim, none}
    struct Pinch {let role:Role;let start:SIMD2<Float>;var latest:SIMD2<Float>}

    init() {
        root.name="pact-spatial-root"
        table.name="tabletop"
        root.addChild(table)
        // A horizontal world-space fallback, not head-locked. The one-shot
        // head anchor will replace this on an available tracked pose.
        table.position=[0,-PactTableGeometry.down,-PactTableGeometry.forward]
        table.orientation=simd_quatf(angle:PactTableGeometry.tilt,axis:[1,0,0])
        table.addChild(landscape.entity);table.addChild(world.entity);table.addChild(overlay.entity)
        table.addChild(elements)
        floorHit.name="game-board-input"
        floorHit.position=[0,-0.005,0]
        floorHit.components.set(InputTargetComponent(allowedInputTypes:.all))
        floorHit.components.set(CollisionComponent(shapes:[.generateBox(size:[PactTableGeometry.width,0.004,PactTableGeometry.depth])]))
        table.addChild(floorHit)
    }

    func start(content: RealityViewContent, controls: Entity?) async {
        guard !active else{return}
        active=true;requestedExit=false
        do {
            try await world.prepare();try landscape.prepare();try overlay.prepare()
            guard active else{return}
            let fm=FileManager.default
            var folder=try fm.url(for:.applicationSupportDirectory,in:.userDomainMask,appropriateFor:nil,create:true).appendingPathComponent("NemesisPact",isDirectory:true)
            #if DEBUG && targetEnvironment(simulator)
            if let id=ProcessInfo.processInfo.environment["PACT_VISION_QA"], UUID(uuidString:id) != nil {
                folder=fm.temporaryDirectory.appendingPathComponent("PactVision-"+id,isDirectory:true)
            }
            #endif
            try fm.createDirectory(at:folder,withIntermediateDirectories:true)
            guard let instance=pact_game_create() else {throw NSError(domain:"PactSpatial",code:2)}
            game=instance
            pact_game_configure(instance,folder.path,Locale.current.language.languageCode?.identifier ?? "en")
            // System-targeted indirect pinches replace raw OpenXR eye-gaze
            // extension. The game is still in its original tabletop XR layout.
            pact_game_configure_xr(instance,true,false,false)
            pact_game_event(instance,"foreground",0,0)
            try? AVAudioSession.sharedInstance().setCategory(.ambient,mode:.default)
            if (try? AVAudioSession.sharedInstance().setActive(true)) != nil {send("audio-ready")}
            content.add(root)
            attachControls(controls)
            recenter()
            let trackingSession=ARKitSession(),tracking=WorldTrackingProvider()
            self.trackingSession=trackingSession;self.tracking=tracking
            if WorldTrackingProvider.isSupported {
                trackingTask=Task { @MainActor [weak self] in
                    do {try await trackingSession.run([tracking])
                        for _ in 0..<20 {
                            self?.positionIfTracked()
                            if self?.pendingRecenter == false {break}
                            try? await Task.sleep(for:.milliseconds(50))
                        }
                    } catch {self?.anchorState="Fixed tabletop • look and pinch"}
                }
            } else {anchorState="Fixed tabletop • look and pinch"}
            updateSubscription=content.subscribe(to:SceneEvents.Update.self){[weak self] event in
                Task { @MainActor in self?.tick(Float(event.deltaTime)) }
            }
            log.notice("Native immersive tabletop started; system indirect pinch and direct input")
        } catch {log.error("Spatial startup failed: \(error.localizedDescription,privacy:.public)");self.error=error.localizedDescription;stop()}
    }

    func attachControls(_ controls:Entity?) {
        guard let controls,controls.parent !== table else{return}
        controlsEntity?.removeFromParent()
        controlsEntity=controls;controls.name="spatial-controls"
        controls.position=[0,0.14,-0.40]
        controls.orientation=simd_quatf(angle:-PactTableGeometry.tilt,axis:[1,0,0])
        controls.scale=SIMD3(repeating:1.18)
        table.addChild(controls)
    }

    func recenter() {
        releaseAll();pendingRecenter=true
        anchorState="Placing tabletop…"
        positionIfTracked()
    }
    private func positionIfTracked() {
        guard pendingRecenter,let tracking else{return}
        if let pose=tracking.queryDeviceAnchor(atTimestamp:CACurrentMediaTime()),pose.isTracked {
            table.transform=PactTableGeometry.placement(head:pose.originFromAnchorTransform)
            pendingRecenter=false
            anchorState="Table anchored • look and pinch"
            log.notice("Placed one-shot yaw-only head-relative table, fixed in scene")
        }
    }

    func suspend() {
        releaseAll();send("suspend");send("audio-lost")
    }
    func resume() {
        if active {send("foreground");send("audio-ready")}
    }
    func stop() {
        suspend();updateSubscription?.cancel(); updateSubscription=nil
        if let game {pact_game_destroy(game)}
        game=nil;active=false;trackingTask?.cancel();trackingTask=nil;trackingSession?.stop();trackingSession=nil;tracking=nil
        try? AVAudioSession.sharedInstance().setActive(false,options:.notifyOthersOnDeactivation)
        controlsEntity?.removeFromParent();controlsEntity=nil
        root.removeFromParent()
        log.notice("Immersive tabletop stopped and input released")
    }

    private func send(_ action:String,_ x:Float=0,_ y:Float=0) {
        guard let game else{return};pact_game_event(game,action,x,y)
    }
    private func tick(_ rawDT:Float) {
        guard active,let game, error == nil else{return}
        positionIfTracked()
        pact_game_update(game,min(0.05,max(0,rawDT)))
        let combat=pact_game_in_combat(game)
        if combat != wasCombat {releaseAll();wasCombat=combat}
        if pact_game_wants_exit(game) {requestedExit=true;return}
        var count:UInt32=0
        guard let ptr=pact_game_vertices(game,&count),count>=3 else{return}
        vertexWorld.removeAll(keepingCapacity:true);vertexUI.removeAll(keepingCapacity:true)
        var skyStart:UInt32=0,skyCount:UInt32=0
        pact_game_spatial_backdrop_span(game,&skyStart,&skyCount)
        let validSky=skyStart<=count && skyCount<=count-skyStart
        let skyEnd=Int(skyStart)+Int(skyCount)
        vertexWorld.reserveCapacity(Int(count));vertexUI.reserveCapacity(Int(count)/2)
        for i in stride(from:0,to:Int(count)/3*3,by:3) {
            if validSky && i>=Int(skyStart) && i<skyEnd {continue}
            if ptr[i].z < -4000 {
                vertexUI.append(ptr[i]);vertexUI.append(ptr[i+1]);vertexUI.append(ptr[i+2]);continue
            }
            let a=SpatialVertex(ptr[i],overlay:false),b=SpatialVertex(ptr[i+1],overlay:false),c=SpatialVertex(ptr[i+2],overlay:false)
            SpatialVertex.appendClipped(a,b,c,into:&vertexWorld)
        }
        do {
            try landscape.update(validSky ? ptr.advanced(by:Int(skyStart)):nil,count:validSky ? Int(skyCount):0)
            try world.update(vertexWorld)
            try vertexUI.withUnsafeBufferPointer {try overlay.update($0.baseAddress,count:$0.count)}
        } catch {self.error=error.localizedDescription;releaseAll();log.error("Spatial rendering update failed: \(error.localizedDescription,privacy:.public)");return}
        syncButtons(game)
        frame += 1
        #if DEBUG && targetEnvironment(simulator)
        // Scripted C ABI smoke only; this is not an OS eye/pinch event.
        if ProcessInfo.processInfo.arguments.contains("--qa-scripted-input") {
            if frame == 30 || frame == 90 {
                let labels = frame == 30 ? ["Make first contact","敵と交渉する"] : ["Sign & enter combat","署名して戦闘へ"]
                if let b=buttonMap.values.first(where:{labels.contains($0.label)}) {
                    send("click",b.rect.x+b.rect.z/2,b.rect.y+b.rect.w/2)
                    log.notice("QA scripted native button (not eye input) \(b.label,privacy:.public)")
                }
            }
        }
        #endif
        if frame==1 || frame%300==0 {log.notice("spatial frame \(self.frame) worldVertices=\(self.vertexWorld.count) uiVertices=\(self.vertexUI.count)")}
    }

    private func syncButtons(_ game:OpaquePointer) {
        let count=pact_game_button_count(game)
        var next=[UInt32:ButtonTarget]()
        for i in 0..<count {
            let id=pact_game_button_id(game,i); if id==0 {continue}
            var x:Float=0,y:Float=0,w:Float=0,h:Float=0,label=[CChar](repeating:0,count:1024)
            guard pact_game_button(game,i,&x,&y,&w,&h,&label,UInt32(label.count)),w>0,h>0 else {continue}
            let text=String(cString:label)
            next[id]=ButtonTarget(id:id,label:text,rect:[x/1280,y/800,w/1280,h/800])
        }
        for (id,entity) in buttonEntities where next[id]==nil {entity.removeFromParent();buttonEntities.removeValue(forKey:id)}
        for (id,b) in next {
            if buttonMap[id]?.rect == b.rect {continue}
            buttonEntities[id]?.removeFromParent()
            let width=max(0.012,b.rect.z*PactTableGeometry.width),depth=max(0.012,b.rect.w*PactTableGeometry.depth)
            let size=SIMD3<Float>(width,0.003,depth)
            // Barely visible proxy over each native game button; RealityKit's
            // system hover highlight is driven by the OS, not by raw gaze.
            var hitMaterial=UnlitMaterial(color:.white)
            hitMaterial.blending = .transparent(opacity:.init(floatLiteral:0.012))
            hitMaterial.writesDepth=false;hitMaterial.readsDepth=false
            let m=ModelEntity(mesh:.generateBox(size:size),materials:[hitMaterial])
            m.name="pact-button-\(id)"
            m.position=PactTableGeometry.position(b.rect.x+b.rect.z/2,b.rect.y+b.rect.w/2,0.004)
            m.components.set(InputTargetComponent(allowedInputTypes:.all))
            m.components.set(CollisionComponent(shapes:[.generateBox(size:size)]))
            m.components.set(HoverEffectComponent())
            elements.addChild(m);buttonEntities[id]=m
        }
        buttonMap=next
    }

    private func button(at uv:SIMD2<Float>) -> ButtonTarget? {
        buttonMap.values.sorted{$0.id<$1.id}.first {
            uv.x >= $0.rect.x && uv.x <= $0.rect.x+$0.rect.z &&
            uv.y >= $0.rect.y && uv.y <= $0.rect.y+$0.rect.w
        }
    }
    private func valid(_ p:SIMD2<Float>) -> Bool {p.x.isFinite && p.y.isFinite && p.x>=0 && p.x<=1 && p.y>=0 && p.y<=1}

    /// Indirect gaze+pinch supplies a selected location from the system at
    /// gesture start. Subsequent event motion is hand/controller interaction,
    /// never continuous eye positions.
    func spatial(_ value:EntityTargetValue<SpatialEventCollection>) {
        guard active,let game else{return}
        for event in value.gestureValue {
            let local=value.convert(event.location3D,from:.local,to:table)
            let uv=PactTableGeometry.uv(local)
            guard uv.x.isFinite,uv.y.isFinite else {release(event.id);continue}
            if event.phase == .active {
                if var old=touches[event.id] {
                    old.latest=uv;touches[event.id]=old
                    switch old.role {
                    case .steer:
                        let delta=uv-old.start
                        if pact_game_uses_relative_hand(game) {
                            send("xr-steer-offset",max(-1,min(1,delta.x)),max(-1,min(1,delta.y)))
                        } else {
                            send("move",max(-1,min(1,delta.x*9)),max(-1,min(1,delta.y*7)))
                        }
                    case .aim:send("aim",max(0,min(1,uv.x)),max(0,min(1,uv.y)))
                    default:break
                    }
                    continue
                }
                guard valid(uv) else {continue}
                let role:Role
                if let b=button(at:uv) {role = .button(b.id)}
                else if !pact_game_in_combat(game) {role = .none}
                else {
                    let left=(uv.x<0.5) != pact_game_left_handed(game)
                    if left && !touches.values.contains(where:{if case .steer=$0.role{return true};return false}) {role = .steer;send("move")}
                    else if !left && !touches.values.contains(where:{if case .aim=$0.role{return true};return false}) {role = .aim;send("aim",uv.x,uv.y);send("fire",1)}
                    else {role = .none}
                }
                touches[event.id]=Pinch(role:role,start:uv,latest:uv)
            } else if event.phase == .ended {
                if let state=touches[event.id], case .button(let id)=state.role,
                   let b=button(at:uv),b.id==id {
                    let c=SIMD2(b.rect.x+b.rect.z/2,b.rect.y+b.rect.w/2)
                    send(pact_game_in_combat(game) ? "xr-ui-click":"click",c.x,c.y)
                    log.notice("Targeted system select accepted")
                }
                release(event.id)
            } else {release(event.id)}
        }
    }
    func cancelGestures(){releaseAll()}
    private func release(_ id:SpatialEventCollection.Event.ID) {
        guard let state=touches.removeValue(forKey:id) else{return}
        switch state.role {case .steer:send("move");send("xr-steer-lost");case .aim:send("fire");send("aim",-1,-1);default:break}
    }
    private func releaseAll() {
        touches.removeAll();send("move");send("fire");send("xr-steer-lost");send("aim",-1,-1)
    }
}
