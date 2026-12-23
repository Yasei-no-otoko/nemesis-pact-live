#!/bin/bash
# Local builds, signing verification and local file export only.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/.build"
project="$root/NemesisPact.xcodeproj"
derived="$build/DerivedData"
action="${1:-check}"
stamp="$(date +%Y%m%d-%H%M%S)-$$"
export PYTHONDONTWRITEBYTECODE=1
python3 "$root/scripts/check_project.py"
python3 "$root/scripts/check_app.py" settings
if [[ "$action" == check ]]; then exit 0; fi

if [[ "$(uname -s)" != Darwin ]]; then
    echo "Xcode on macOS is required for $action." >&2
    exit 1
fi
mkdir -p "$build"
xcodebuild -version
args=(-project "$project" -scheme NemesisPact -derivedDataPath "$derived")
if [[ -n "${PACT_PRIVACY_POLICY_URL:-}" ]]; then
    args+=("PACT_PRIVACY_POLICY_URL=$PACT_PRIVACY_POLICY_URL")
fi
if [[ -n "${CURRENT_PROJECT_VERSION:-}" ]]; then
    args+=("CURRENT_PROJECT_VERSION=$CURRENT_PROJECT_VERSION")
fi

case "$action" in
    simulator)
        xcodebuild "${args[@]}" -configuration Debug -destination 'generic/platform=iOS Simulator' \
            ONLY_ACTIVE_ARCH=NO CODE_SIGNING_ALLOWED=NO build
        ;;
    test)
        if [[ -n "${SIMULATOR_UDID:-}" ]]; then
            devices="$SIMULATOR_UDID"
        else
            devices="$(xcrun simctl list devices available --json | python3 "$root/scripts/simulators.py")"
        fi
        for udid in $devices; do
            xcodebuild "${args[@]}" -configuration Debug -destination "platform=iOS Simulator,id=$udid" \
                -parallel-testing-enabled NO -resultBundlePath "$build/Test-$stamp-$udid.xcresult" test
        done
        ;;
    device)
        bundle="${PRODUCT_BUNDLE_IDENTIFIER:-net.nemesispact.nativegame}"
        xcodebuild "${args[@]}" -configuration Release -destination 'generic/platform=iOS' \
            CODE_SIGNING_ALLOWED=NO "PRODUCT_BUNDLE_IDENTIFIER=$bundle" build
        python3 "$root/scripts/check_app.py" device \
            "$derived/Build/Products/Release-iphoneos/NemesisPact.app" --bundle "$bundle"
        ;;
    archive|export)
        : "${DEVELOPMENT_TEAM:?Set DEVELOPMENT_TEAM to your Apple signing team.}"
        : "${PRODUCT_BUNDLE_IDENTIFIER:?Set PRODUCT_BUNDLE_IDENTIFIER to your registered App ID.}"
        if [[ "$action" == archive ]]; then
            archive="$build/NemesisPact-$stamp.xcarchive"
            xcodebuild "${args[@]}" -configuration Release -destination 'generic/platform=iOS' \
                "DEVELOPMENT_TEAM=$DEVELOPMENT_TEAM" "PRODUCT_BUNDLE_IDENTIFIER=$PRODUCT_BUNDLE_IDENTIFIER" \
                -archivePath "$archive" archive
            python3 "$root/scripts/check_app.py" archive "$archive"
            printf 'Signed archive: %s\n' "$archive"
        else
            archive="${2:?Specify the .xcarchive path.}"
            python3 "$root/scripts/check_app.py" archive "$archive"
            output="$build/Export-$stamp"
            xcodebuild -exportArchive -archivePath "$archive" -exportPath "$output" \
                -exportOptionsPlist "$root/scripts/ExportOptions.plist"
            ipas=("$output"/*.ipa)
            python3 "$root/scripts/check_app.py" ipa "${ipas[0]}"
            printf 'Local IPA: %s\n' "${ipas[0]}"
        fi
        ;;
    *)
        echo "Usage: bash $0 {check|simulator|test|device|archive|export [archive.xcarchive]}" >&2
        exit 2
        ;;
esac
