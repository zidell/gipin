#!/bin/bash
# CI 빌드만 포장한다. 개발자의 설치본은 건드리지 않는다.
set -euo pipefail
app=build/Gipin.app
root=dmg-root
dmg=gipin-macos-arm64.dmg

if [[ "$SIGN_RELEASE" == true ]]; then
  identity=$(security find-identity -v -p codesigning |
    awk -v team="($TEAM_ID)" '/"Developer ID Application: / && index($0,team) {print $2}')
  [[ "$identity" =~ ^[A-Fa-f0-9]{40}$ ]] || { echo "Expected one matching Developer ID Application identity" >&2; exit 1; }
  macdeployqt "$app" -always-overwrite "-sign-for-notarization=$identity"
  codesign -dv --verbose=2 "$app" 2>&1 | grep -Fx "TeamIdentifier=$TEAM_ID" >/dev/null
else
  macdeployqt "$app" -always-overwrite
  codesign --force --deep --sign - "$app"
fi
codesign --verify --deep --strict "$app"

mkdir "$root"
cp -R "$app" "$root/"
ln -s /Applications "$root/Applications"
hdiutil create -volname Gipin -srcfolder "$root" -format UDZO "$dmg"

if [[ "$SIGN_RELEASE" == true ]]; then
  codesign --sign "$identity" --timestamp "$dmg"
  codesign --verify "$dmg"
  xcrun notarytool submit "$dmg" --apple-id "$APPLE_ID" --password "$APPLE_PASSWORD" \
    --team-id "$TEAM_ID" --wait --timeout 30m --output-format json |
    jq -e '.status == "Accepted"' >/dev/null
  xcrun stapler staple "$dmg"
  xcrun stapler validate "$dmg"
  spctl --assess --type open --context context:primary-signature "$dmg"
  echo "Developer ID signed and notarized" > mac-signing.txt
else
  echo "ad-hoc signed, not notarized" > mac-signing.txt
fi
hdiutil verify "$dmg"
