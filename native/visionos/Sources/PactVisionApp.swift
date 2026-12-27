import SwiftUI
import RealityKit

@MainActor final class PactWorldState:ObservableObject {
    @Published var showing=false
    @Published var opening=false
    @Published var style:ImmersionStyle = .mixed
    @Published var error:String?
}

@main struct PactVisionApp:App {
    @StateObject private var state=PactWorldState()
    var body:some SwiftUI.Scene {
        WindowGroup(id:"pact-launcher") { PactLauncher(state:state) }
            .defaultSize(width:520,height:360).windowStyle(.plain)
        ImmersiveSpace(id:"pact-table") { PactRealityView(state:state) }
            .immersionStyle(selection:$state.style,in:.mixed,.full)
    }
}

struct PactLauncher:View {
    @ObservedObject var state:PactWorldState
    @Environment(\.openImmersiveSpace) private var openImmersiveSpace
    @Environment(\.dismissImmersiveSpace) private var dismissImmersiveSpace
    @Environment(\.dismissWindow) private var dismissWindow
    var body:some View {
        VStack(alignment:.leading,spacing:18) {
            Text("NEMESIS PACT").font(.largeTitle.weight(.semibold))
            Text("Spatial Contract Table").font(.title2).foregroundStyle(.secondary)
            Text("A horizontal 3D arena below your sight line. Look and pinch to choose a contract; pinch and move to steer or aim.")
                .font(.body)
            Toggle("Fully immersive environment",isOn:Binding(get:{ state.style is FullImmersionStyle },set:{state.style=$0 ? .full:.mixed})).disabled(state.showing || state.opening)
            if let error=state.error {Text(error).foregroundStyle(.red)}
            Button(state.showing ? "Leave immersive table":"Enter immersive table") {
                Task {
                    if state.showing {await dismissImmersiveSpace();state.showing=false}
                    else {await enter()}
                }
            }.buttonStyle(.borderedProminent).disabled(state.opening)
        }.padding(28).glassBackgroundEffect().opacity(state.showing ? 0:1).allowsHitTesting(!state.showing)
        #if DEBUG && targetEnvironment(simulator)
        .task {
            if ProcessInfo.processInfo.arguments.contains("--qa-open-immersive") && !state.showing {
                if ProcessInfo.processInfo.arguments.contains("--qa-full") {state.style = .full}
                await enter()
                if ProcessInfo.processInfo.arguments.contains("--qa-cycle-immersive") {
                    try? await Task.sleep(for:.seconds(3))
                    await dismissImmersiveSpace();state.showing=false
                    try? await Task.sleep(for:.seconds(1))
                    await enter()
                }
            }
        }
        #endif
    }
    @MainActor private func enter() async {
        guard !state.opening else{return}
        state.opening=true;defer{state.opening=false}
        switch await openImmersiveSpace(id:"pact-table") {
        case .opened:
            state.showing=true
            #if DEBUG && targetEnvironment(simulator)
            if ProcessInfo.processInfo.arguments.contains("--qa-cycle-immersive") {return}
            #endif
            dismissWindow(id:"pact-launcher")
        case .userCancelled:state.error="Immersive space was cancelled."
        case .error:state.error="Unable to open immersive space."
        @unknown default:state.error="Immersive space unavailable."
        }
    }
}

struct PactRealityView:View {
    @ObservedObject var state:PactWorldState
    @StateObject private var session=PactSpatialSession()
    @Environment(\.dismissImmersiveSpace) private var dismissImmersiveSpace
    @Environment(\.openWindow) private var openWindow
    @Environment(\.scenePhase) private var scenePhase
    var body:some View {
        RealityView { content,attachments in
            await session.start(content:content,controls:attachments.entity(for:"controls"))
        } update:{ _,attachments in session.attachControls(attachments.entity(for:"controls")) }
        attachments:{
            Attachment(id:"controls") {
                HStack(spacing:12) {
                    VStack(alignment:.leading,spacing:3) {
                        Text("NEMESIS PACT • Spatial").font(.headline)
                        Text(session.error ?? session.anchorState).font(.caption)
                    }
                    Button("Recenter",systemImage:"viewfinder"){session.recenter()}
                    Button("Exit",systemImage:"xmark"){Task{await leave()}}
                }.padding(10).glassBackgroundEffect()
            }
        }
        .gesture(SpatialEventGesture().targetedToAnyEntity().onChanged{v in session.spatial(v)}.onEnded{v in session.spatial(v)})
        .onChange(of:scenePhase) {_,phase in
            if phase == .active { session.resume() } else {session.suspend()}
        }
        .onChange(of:session.requestedExit){_,exit in if exit {Task{await leave()}}}
        .onDisappear{session.stop();if state.showing {state.showing=false;openWindow(id:"pact-launcher")}}
    }
    @MainActor private func leave() async {
        session.stop();state.showing=false;await dismissImmersiveSpace();openWindow(id:"pact-launcher")
    }
}
