#!/usr/bin/env python3
"""Generate the deliberately separate visionOS target; iOS project untouched."""
from pathlib import Path
from hashlib import sha1
root=Path(__file__).resolve().parent
project=root/"PactVision.xcodeproj"
project.mkdir(exist_ok=True)
def id(name): return sha1(("PactVision:"+name).encode()).hexdigest()[:24].upper()
def q(s): return '"'+s.replace('"','\\"')+'"'
def line(k,v): return f"{k} = {v};"
objects=[]
def obj(key,isa,**properties):
    props=" ".join(line(k,v) for k,v in properties.items())
    objects.append(f"  {id(key)} = {{ isa = {isa}; {props} }};")
    return id(key)
def ids(xs): return "("+", ".join(xs)+")"
sources=["Sources/PactArtRaster.swift","Sources/PactSpatialGeometry.swift","Sources/PactSpatialSession.swift","Sources/PactVisionApp.swift"] + ["../game/"+n+".cpp" for n in ("art","checkpoint","pilot_profile","locale","pact_game","simulation","simulation_combat","simulation_pilot","table_art","xr_console")]+["../audio/audio.cpp","../audio/mixer.cpp"]
resources=["Resources/PactVertexMaterial.usda","../ios/NemesisPact/PrivacyInfo.xcprivacy","../game/fonts/Barlow-OFL.txt","../game/fonts/BIZUDPGothic-OFL.txt","../game/fonts/InstrumentSerif-OFL.txt"]
frameworks=["AudioToolbox","AVFoundation","SwiftUI","RealityKit","Metal","UIKit"]
refs=[]; sourceBuild=[]; resBuild=[]; frameworkBuild=[]
for p in sources+resources:
    typ="sourcecode.swift" if p.endswith(".swift") else "sourcecode.cpp.cpp" if p.endswith(".cpp") else "text.xml" if p.endswith(".xcprivacy") else "text"
    assert (root/p).exists(),p
    ref=obj("ref:"+p,"PBXFileReference",lastKnownFileType=typ,name=q(Path(p).name),path=q(p),sourceTree="SOURCE_ROOT");refs.append(ref)
    b=obj("build:"+p,"PBXBuildFile",fileRef=ref)
    (sourceBuild if p in sources else resBuild).append(b)
for f in frameworks:
    ref=obj("framework:"+f,"PBXFileReference",lastKnownFileType="wrapper.framework",name=q(f+".framework"),path=q("System/Library/Frameworks/"+f+".framework"),sourceTree="SDKROOT")
    refs.append(ref); frameworkBuild.append(obj("fbuild:"+f,"PBXBuildFile",fileRef=ref))
product=obj("product","PBXFileReference",explicitFileType="wrapper.application",includeInIndex="0",path=q("PactVision.app"),sourceTree="BUILT_PRODUCTS_DIR")
products=obj("products","PBXGroup",children=ids([product]),name=q("Products"),sourceTree=q("<group>"))
main=obj("main","PBXGroup",children=ids(refs+[products]),sourceTree=q("<group>"))
sp=obj("sources","PBXSourcesBuildPhase",buildActionMask="2147483647",files=ids(sourceBuild),runOnlyForDeploymentPostprocessing="0")
rp=obj("resources","PBXResourcesBuildPhase",buildActionMask="2147483647",files=ids(resBuild),runOnlyForDeploymentPostprocessing="0")
fp=obj("frameworks","PBXFrameworksBuildPhase",buildActionMask="2147483647",files=ids(frameworkBuild),runOnlyForDeploymentPostprocessing="0")
projconf=[]; targetconf=[]
def settings(d):return "{ "+" ".join(line(k,q(v)) for k,v in d.items())+" }"
for name in ("Debug","Release"):
    common={"SDKROOT":"xros","XROS_DEPLOYMENT_TARGET":"2.0","CLANG_ENABLE_MODULES":"YES","CLANG_CXX_LANGUAGE_STANDARD":"c++20","CLANG_CXX_LIBRARY":"libc++","SWIFT_VERSION":"5.0","GCC_C_LANGUAGE_STANDARD":"gnu17","GCC_OPTIMIZATION_LEVEL":"0" if name=="Debug" else "3","SWIFT_OPTIMIZATION_LEVEL":"-Onone" if name=="Debug" else "-O","SWIFT_ACTIVE_COMPILATION_CONDITIONS":"DEBUG" if name=="Debug" else ""}
    projconf.append(obj("pconf:"+name,"XCBuildConfiguration",buildSettings=settings(common),name=name))
    t={"PRODUCT_NAME":"PactVision","PRODUCT_BUNDLE_IDENTIFIER":"net.nemesispact.nativegame.vision","CODE_SIGN_STYLE":"Automatic","SUPPORTED_PLATFORMS":"xros xrsimulator","TARGETED_DEVICE_FAMILY":"7","MARKETING_VERSION":"1.4.0","CURRENT_PROJECT_VERSION":"3","SWIFT_OBJC_BRIDGING_HEADER":"../game/pact_game.h","HEADER_SEARCH_PATHS":"$(inherited) $(SRCROOT)/../game $(SRCROOT)/../audio","GENERATE_INFOPLIST_FILE":"YES","INFOPLIST_KEY_CFBundleDisplayName":"NEMESIS PACT Spatial","INFOPLIST_KEY_UIApplicationSceneManifest_Generation":"YES","INFOPLIST_KEY_NSWorldSensingUsageDescription":"Place the tabletop once relative to your head position.","LD_RUNPATH_SEARCH_PATHS":"$(inherited) @executable_path/Frameworks","SWIFT_EMIT_LOC_STRINGS":"YES","ENABLE_USER_SCRIPT_SANDBOXING":"YES"}
    targetconf.append(obj("tconf:"+name,"XCBuildConfiguration",buildSettings=settings(t),name=name))
pcl=obj("pcl","XCConfigurationList",buildConfigurations=ids(projconf),defaultConfigurationIsVisible="0",defaultConfigurationName="Release")
tcl=obj("tcl","XCConfigurationList",buildConfigurations=ids(targetconf),defaultConfigurationIsVisible="0",defaultConfigurationName="Release")
target=obj("target","PBXNativeTarget",buildConfigurationList=tcl,buildPhases=ids([sp,fp,rp]),buildRules="()",dependencies="()",name=q("PactVision"),productName=q("PactVision"),productReference=product,productType=q("com.apple.product-type.application"))
prj=obj("project","PBXProject",attributes='{ LastSwiftUpdateCheck = 2730; LastUpgradeCheck = 2730; }',buildConfigurationList=pcl,compatibilityVersion=q("Xcode 14.0"),developmentRegion="en",hasScannedForEncodings="0",knownRegions="(en, Base, ja)",mainGroup=main,productRefGroup=products,projectDirPath=q(""),projectRoot=q(""),targets=ids([target]))
(project/"project.pbxproj").write_text("// !$*UTF8*$!\n{ archiveVersion = 1; classes = {}; objectVersion = 56; objects = {\n"+"\n".join(objects)+"\n}; rootObject = "+prj+"; }\n")
scheme=project/"xcshareddata/xcschemes/PactVision.xcscheme";scheme.parent.mkdir(exist_ok=True,parents=True)
ref=f'<BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="{target}" BuildableName="PactVision.app" BlueprintName="PactVision" ReferencedContainer="container:PactVision.xcodeproj"/>'
scheme.write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion="2730" version="1.7">
<BuildAction parallelizeBuildables="YES" buildImplicitDependencies="YES"><BuildActionEntries><BuildActionEntry buildForTesting="YES" buildForRunning="YES" buildForProfiling="YES" buildForArchiving="YES" buildForAnalyzing="YES">{ref}</BuildActionEntry></BuildActionEntries></BuildAction>
<TestAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.DebuggerFoundation.Launcher.LLDB" shouldUseLaunchSchemeArgsEnv="YES"/>
<LaunchAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.DebuggerFoundation.Launcher.LLDB" launchStyle="0" useCustomWorkingDirectory="NO" ignoresPersistentStateOnLaunch="NO" debugDocumentVersioning="YES" debugServiceExtension="internal" allowLocationSimulation="YES"><BuildableProductRunnable runnableDebuggingMode="0">{ref}</BuildableProductRunnable></LaunchAction>
<ProfileAction buildConfiguration="Release" shouldUseLaunchSchemeArgsEnv="YES" useCustomWorkingDirectory="NO" debugDocumentVersioning="YES"><BuildableProductRunnable runnableDebuggingMode="0">{ref}</BuildableProductRunnable></ProfileAction>
<AnalyzeAction buildConfiguration="Debug"/><ArchiveAction buildConfiguration="Release" revealArchiveInOrganizer="YES"/>
</Scheme>
''')
print("PactVision project generated",len(sources),"sources")
