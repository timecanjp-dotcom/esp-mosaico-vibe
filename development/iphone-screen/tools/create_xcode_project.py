#!/usr/bin/env python3
"""Generate the two-target Xcode project without third-party tooling."""
import argparse
import hashlib
import json
import pathlib
import plistlib

ROOT = pathlib.Path(__file__).resolve().parents[1] / 'ios'

def identifier(name):
    return hashlib.sha256(name.encode()).hexdigest()[:24].upper()

def encode(value, depth=0):
    if isinstance(value, dict):
        return '{\n' + ''.join('\t' * (depth + 1) + json.dumps(k) + ' = ' +
            encode(v, depth + 1) + ';\n' for k, v in value.items()) + '\t' * depth + '}'
    if isinstance(value, list):
        return '(\n' + ''.join('\t' * (depth + 1) + encode(v, depth + 1) + ',\n'
            for v in value) + '\t' * depth + ')'
    return json.dumps(str(value))

def generate(team='', bundle='com.example.MosaicoScreen'):
    objects = {}
    def add(object_name, isa, **fields):
        key = identifier(object_name)
        objects[key] = dict(isa=isa, **fields)
        return key
    files = {}
    app_modules = ['MosaicoScreen/RecordingImport.swift', 'MosaicoScreen/RecordingIntelligence.swift',
                   'MosaicoScreen/RecordingModule.swift', 'MosaicoScreen/CameraPhotoModule.swift', 'MosaicoScreen/CameraAlbum.swift',
                   'MosaicoScreen/BoardWiFi.swift', 'MosaicoScreen/RadioStations.swift']
    for path in ['Shared/ScreenConfig.swift', 'MosaicoScreen/MosaicoScreenApp.swift',
                 'ScreenBroadcast/SampleHandler.swift', 'MosaicoScreen/Info.plist',
                 'ScreenBroadcast/Info.plist', *app_modules]:
        kind = 'sourcecode.swift' if path.endswith('.swift') else 'text.plist.xml'
        files[path] = add(path, 'PBXFileReference', lastKnownFileType=kind,
                          path=path, sourceTree='<group>')
    app_product = add('app product', 'PBXFileReference', explicitFileType='wrapper.application',
                       path='MosaicoScreen.app', sourceTree='BUILT_PRODUCTS_DIR')
    ext_product = add('ext product', 'PBXFileReference', explicitFileType='wrapper.app-extension',
                       path='ScreenBroadcast.appex', sourceTree='BUILT_PRODUCTS_DIR')
    products = add('products', 'PBXGroup', name='Products',
                    children=[app_product, ext_product], sourceTree='<group>')
    main_group = add('main group', 'PBXGroup', children=list(files.values()) + [products],
                     sourceTree='<group>')
    targets = []
    for target, source, product, product_type in [
        ('MosaicoScreen', 'MosaicoScreen/MosaicoScreenApp.swift', app_product,
         'com.apple.product-type.application'),
        ('ScreenBroadcast', 'ScreenBroadcast/SampleHandler.swift', ext_product,
         'com.apple.product-type.app-extension')]:
        module_sources = app_modules if target == 'MosaicoScreen' else []
        sources = [add(target + ':' + p, 'PBXBuildFile', fileRef=files[p])
                   for p in ['Shared/ScreenConfig.swift', source, *module_sources]]
        source_phase = add(target + ' sources', 'PBXSourcesBuildPhase',
            buildActionMask=2147483647, files=sources, runOnlyForDeploymentPostprocessing=0)
        framework_phase = add(target + ' frameworks', 'PBXFrameworksBuildPhase',
            buildActionMask=2147483647, files=[], runOnlyForDeploymentPostprocessing=0)
        phases = [source_phase, framework_phase]
        dependencies = []
        if target == 'MosaicoScreen':
            embedded = add('embed extension file', 'PBXBuildFile', fileRef=ext_product,
                settings={'ATTRIBUTES': ['RemoveHeadersOnCopy']})
            phases.append(add('embed extension', 'PBXCopyFilesBuildPhase',
                buildActionMask=2147483647, dstPath='', dstSubfolderSpec=13,
                files=[embedded], name='Embed App Extensions', runOnlyForDeploymentPostprocessing=0))
            proxy = add('extension proxy', 'PBXContainerItemProxy',
                containerPortal=identifier('project'), proxyType=1,
                remoteGlobalIDString=identifier('ScreenBroadcast target'), remoteInfo='ScreenBroadcast')
            dependencies.append(add('extension dependency', 'PBXTargetDependency',
                target=identifier('ScreenBroadcast target'), targetProxy=proxy))
        configs = []
        for config in ['Debug', 'Release']:
            settings = {
                'PRODUCT_NAME': '$(TARGET_NAME)', 'SDKROOT': 'iphoneos',
                'SUPPORTED_PLATFORMS': 'iphoneos iphonesimulator',
                'IPHONEOS_DEPLOYMENT_TARGET': '17.0', 'SWIFT_VERSION': '5.0',
                'TARGETED_DEVICE_FAMILY': '1', 'CODE_SIGN_STYLE': 'Automatic',
                'DEVELOPMENT_TEAM': team, 'GENERATE_INFOPLIST_FILE': 'NO',
                'INFOPLIST_FILE': target + '/Info.plist',
                'PRODUCT_BUNDLE_IDENTIFIER': bundle + ('.broadcast' if target == 'ScreenBroadcast' else ''),
                'MARKETING_VERSION': '0.1.0', 'CURRENT_PROJECT_VERSION': '1',
                'SWIFT_OPTIMIZATION_LEVEL': '-Onone' if config == 'Debug' else '-O',
                'LD_RUNPATH_SEARCH_PATHS': ['$(inherited)', '@executable_path/Frameworks',
                                           '@executable_path/../../Frameworks'],
            }
            if target == 'MosaicoScreen':
                settings['CODE_SIGN_ENTITLEMENTS'] = 'MosaicoScreen/MosaicoScreen.entitlements'
            if target == 'ScreenBroadcast':
                settings.update(APPLICATION_EXTENSION_API_ONLY='YES', SKIP_INSTALL='YES')
            configs.append(add(target + config, 'XCBuildConfiguration', name=config,
                               buildSettings=settings))
        config_list = add(target + ' configurations', 'XCConfigurationList',
            buildConfigurations=configs, defaultConfigurationIsVisible=0, defaultConfigurationName='Release')
        targets.append(add(target + ' target', 'PBXNativeTarget',
            buildConfigurationList=config_list, buildPhases=phases, buildRules=[],
            dependencies=dependencies, name=target, productName=target,
            productReference=product, productType=product_type))
    configs = [add('project ' + name, 'XCBuildConfiguration', name=name,
                  buildSettings={'CLANG_ENABLE_MODULES': 'YES', 'SWIFT_VERSION': '5.0'})
               for name in ['Debug', 'Release']]
    config_list = add('project configs', 'XCConfigurationList', buildConfigurations=configs,
                      defaultConfigurationIsVisible=0, defaultConfigurationName='Release')
    project_id = add('project', 'PBXProject', attributes={
        'LastUpgradeCheck': '1600',
        'TargetAttributes': {targets[0]: {'SystemCapabilities': {
            'com.apple.HotspotConfiguration': {'enabled': 1}}}}},
        buildConfigurationList=config_list, compatibilityVersion='Xcode 14.0',
        developmentRegion='en', knownRegions=['en', 'Base'], mainGroup=main_group,
        productRefGroup=products, projectDirPath='', projectRoot='', targets=targets)
    project = ROOT / 'MosaicoScreen.xcodeproj'
    project.mkdir(exist_ok=True)
    (project / 'project.pbxproj').write_text('// !$*UTF8*$!\n' + encode({
        'archiveVersion': 1, 'classes': {}, 'objectVersion': 56,
        'objects': objects, 'rootObject': project_id}) + '\n')
    base = {'CFBundleDevelopmentRegion': 'en', 'CFBundleExecutable': '$(EXECUTABLE_NAME)',
        'CFBundleIdentifier': '$(PRODUCT_BUNDLE_IDENTIFIER)', 'CFBundleInfoDictionaryVersion': '6.0',
        'CFBundleName': '$(PRODUCT_NAME)', 'CFBundleShortVersionString': '$(MARKETING_VERSION)',
        'CFBundleVersion': '$(CURRENT_PROJECT_VERSION)',
        'NSAppTransportSecurity': {'NSAllowsLocalNetworking': True}}
    app = dict(base, CFBundlePackageType='APPL', CFBundleDisplayName='Mosaico',
        LSRequiresIPhoneOS=True, UILaunchScreen={},
        UIApplicationSceneManifest={'UIApplicationSupportsMultipleScenes': False, 'UISceneConfigurations': {'UIWindowSceneSessionRoleApplication': [{'UISceneConfigurationName': 'Default Configuration', 'UISceneDelegateClassName': '$(PRODUCT_MODULE_NAME).SceneDelegate'}]}},
        UISupportedInterfaceOrientations=['UIInterfaceOrientationPortrait'],
        NSLocalNetworkUsageDescription='Share your screen and import recordings over the Mosaico board Wi-Fi connection.')
    app['NSCameraUsageDescription'] = '用于扫描开发板的照片分享二维码，以及相机投屏测试。'
    app['NSPhotoLibraryAddUsageDescription'] = '将选中的开发板照片原图保存到 iPhone 相册。'
    (ROOT / 'MosaicoScreen/MosaicoScreen.entitlements').write_bytes(plistlib.dumps({
        'com.apple.developer.networking.HotspotConfiguration': True}))
    ext = dict(base, CFBundlePackageType='XPC!', CFBundleDisplayName='Mosaico Screen',
        NSExtension={'NSExtensionPointIdentifier': 'com.apple.broadcast-services-upload',
            'NSExtensionPrincipalClass': '$(PRODUCT_MODULE_NAME).SampleHandler',
            'RPBroadcastProcessMode': 'RPBroadcastProcessModeSampleBuffer'})
    for name, info in [('MosaicoScreen', app), ('ScreenBroadcast', ext)]:
        with (ROOT / name / 'Info.plist').open('wb') as stream:
            plistlib.dump(info, stream)
    schemes = project / 'xcshareddata' / 'xcschemes'
    schemes.mkdir(parents=True, exist_ok=True)
    (schemes / 'MosaicoScreen.xcscheme').write_text('''<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion="1600" version="1.3">
<BuildAction parallelizeBuildables="YES" buildImplicitDependencies="YES"><BuildActionEntries>
<BuildActionEntry buildForTesting="YES" buildForRunning="YES" buildForProfiling="YES" buildForArchiving="YES" buildForAnalyzing="YES">
<BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="%s" BuildableName="MosaicoScreen.app" BlueprintName="MosaicoScreen" ReferencedContainer="container:MosaicoScreen.xcodeproj"/>
</BuildActionEntry></BuildActionEntries></BuildAction>
<LaunchAction buildConfiguration="Debug" selectedDebuggerIdentifier="Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier="Xcode.IDEFoundation.Launcher.LLDB" launchStyle="0" useCustomWorkingDirectory="NO" ignoresPersistentStateOnLaunch="NO" debugDocumentVersioning="YES" debugServiceExtension="internal" allowLocationSimulation="YES">
<BuildableProductRunnable runnableDebuggingMode="0"><BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="%s" BuildableName="MosaicoScreen.app" BlueprintName="MosaicoScreen" ReferencedContainer="container:MosaicoScreen.xcodeproj"/></BuildableProductRunnable>
</LaunchAction><ProfileAction buildConfiguration="Release" shouldUseLaunchSchemeArgsEnv="YES" savedToolIdentifier="" useCustomWorkingDirectory="NO" debugDocumentVersioning="YES"/><AnalyzeAction buildConfiguration="Debug"/><ArchiveAction buildConfiguration="Release" revealArchiveInOrganizer="YES"/>
</Scheme>''' % (targets[0], targets[0]))
    print(project)

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--team', default='')
    parser.add_argument('--bundle-id', default='com.example.MosaicoScreen')
    args = parser.parse_args()
    generate(args.team, args.bundle_id)
