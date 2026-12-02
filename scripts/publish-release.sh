#!/bin/bash
# Lägger upp den version som make-release.sh har byggt som en release på GitHub.
# Där hittar knappen UPDATE i pluginet den, så att alla som har Lindra kan uppdatera.
#
#   ./scripts/make-release.sh && ./scripts/publish-release.sh
#
# Kräver:
# - GitHub CLI (gh) som är inloggat (brew install gh && gh auth login)
# - att projektet har en remote "origin" på GitHub och att releaseFeed i
#   Source/update/UpdateConfig.h pekar på dess releaser
# - att versionen är sparad i git och taggad (till exempel v1.7)
# - signeringsnyckeln från scripts/make-update-key.sh

set -euo pipefail
cd "$(dirname "$0")/.."

VERSION=$(sed -n 's/^project(Lindra VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
TAG="v${VERSION%.0}"
ZIP="Release/Lindra-$VERSION-macOS.zip"
MANIFEST="Release/lindra-update.json"
KEY="$HOME/Library/Application Support/Lindra Release/update-signing-key.pem"

fail() { echo "Avbryter: $*" >&2; exit 1; }

command -v gh > /dev/null || fail "GitHub CLI (gh) saknas. Installera det med: brew install gh"
gh auth status > /dev/null 2>&1 || fail "gh är inte inloggat. Kör: gh auth login"
[ -f "$KEY" ] || fail "signeringsnyckeln saknas: $KEY"
[ -f "$ZIP" ] || fail "$ZIP saknas. Kör ./scripts/make-release.sh först."
[ -z "$(git status --porcelain)" ] || fail "det finns ändringar som inte är sparade i git."
git rev-parse -q --verify "refs/tags/$TAG" > /dev/null || fail "taggen $TAG saknas."
[ "$(git rev-list -n 1 "$TAG")" = "$(git rev-parse HEAD)" ] || fail "taggen $TAG pekar inte på den senaste committen."

REPO_URL=$(gh repo view --json url -q .url) || fail "hittar inget GitHub-repo för origin."
FEED=$(sed -n 's/.*releaseFeed = "\(.*\)";.*/\1/p' Source/update/UpdateConfig.h)
[ "$FEED" = "$REPO_URL/releases" ] || fail "releaseFeed i Source/update/UpdateConfig.h är \"$FEED\" men ska vara \"$REPO_URL/releases\"."

# The key built into the plug-in must belong to the signing key
KEY_HEX=$(openssl ec -in "$KEY" -pubout -outform DER 2> /dev/null | tail -c 65 | xxd -p | tr -d '\n')
HEADER_HEX=$(grep -o '0x[0-9a-f][0-9a-f]' Source/update/UpdateKey.h | sed 's/0x//' | tr -d '\n')
[ "$KEY_HEX" = "$HEADER_HEX" ] || fail "nyckeln i Source/update/UpdateKey.h hör inte ihop med signeringsnyckeln."

# The zip must hold this version
ZIPPED_VERSION=$(unzip -p "$ZIP" "Lindra $VERSION/Lindra.component/Contents/Info.plist" 2> /dev/null \
                 | grep -A1 CFBundleShortVersionString | sed -n 's/.*<string>\(.*\)<\/string>.*/\1/p')
[ "$ZIPPED_VERSION" = "$VERSION" ] || fail "$ZIP innehåller inte Lindra $VERSION."

NOTES=$(git log -1 --format=%b "$TAG" | grep -v -i '^co-authored-by:' || true)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

echo "==> Signerar $ZIP"
SHA=$(shasum -a 256 "$ZIP" | cut -d' ' -f1)
SIZE=$(stat -f%z "$ZIP")

python3 - "$VERSION" "$TAG" "$(basename "$ZIP")" "$SHA" "$SIZE" "$NOTES" > "$TMP/payload.json" <<'EOF'
import json, sys
version, tag, file, sha, size, notes = sys.argv[1:7]
sys.stdout.write(json.dumps({"product": "Lindra", "version": version, "tag": tag, "file": file,
                             "sha256": sha, "size": int(size), "notes": notes.strip()},
                            ensure_ascii=False))
EOF

openssl dgst -sha256 -sign "$KEY" -out "$TMP/payload.sig" "$TMP/payload.json"
openssl ec -in "$KEY" -pubout -out "$TMP/public.pem" 2> /dev/null
openssl dgst -sha256 -verify "$TMP/public.pem" -signature "$TMP/payload.sig" "$TMP/payload.json" > /dev/null \
    || fail "signaturen gick inte att kontrollera."

python3 - "$TMP/payload.json" "$TMP/payload.sig" > "$MANIFEST" <<'EOF'
import base64, json, sys
payload = open(sys.argv[1], "rb").read()
signature = open(sys.argv[2], "rb").read()
print(json.dumps({"payload": base64.b64encode(payload).decode(),
                  "signature": base64.b64encode(signature).decode()}, indent=2))
EOF

echo "==> Skickar main och $TAG till GitHub"
GIT_TERMINAL_PROMPT=0 git -c credential.helper= -c "credential.helper=!$(command -v gh) auth git-credential" \
    push origin main "$TAG"

echo "==> Skapar releasen $TAG"
gh release create "$TAG" "$ZIP" "$MANIFEST" --verify-tag --latest \
   --title "Lindra ${TAG#v}" --notes "$NOTES"

echo "==> Hämtar uppdateringen från GitHub och installerar den i tillfälliga mappar, som pluginet gör"
LIVE_TEST=build/LindraUpdateTests_artefacts/Release/LindraUpdateTests
"$LIVE_TEST" --live | tail -5 \
    || fail "releasen är uppe, men uppdateringen gick inte att hämta och installera. Kör testet igen: $LIVE_TEST --live"

echo ""
echo "Klart: $REPO_URL/releases/tag/$TAG"
echo "Alla som har Lindra ser knappen UPDATE nästa gång de öppnar pluginet (högst ett dygn senare)."
