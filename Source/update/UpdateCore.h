#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace lindra::update
{
/** What a signed lindra-update.json says about a release. */
struct Release
{
    juce::String version;   // "1.7.0"
    juce::String tag;       // "v1.7"
    juce::String file;      // "Lindra-1.7.0-macOS.zip"
    juce::String sha256;    // lower-case hex SHA-256 of the zip
    juce::int64 size = 0;   // size of the zip in bytes
    juce::String notes;     // what's new
};

/** No release zip is larger than this (the zip for 1.6 is 30 MB). */
inline constexpr juce::int64 maxReleaseBytes = juce::int64 (512) * 1024 * 1024;

/** Where an update is installed. */
struct InstallTargets
{
    juce::File auFolder, vst3Folder, appFolder;

    /** ~/Library/Audio/Plug-Ins/Components, ~/Library/Audio/Plug-Ins/VST3 and ~/Applications,
        the same places as "Installera Lindra.command". */
    static InstallTargets forCurrentUser();
};

/** True if candidate (for example "1.10.0") is a later version than current (for example "1.9.2"). */
bool isNewerVersion (const juce::String& candidate, const juce::String& current);

/** Checks an ECDSA P-256 signature over the SHA-256 of message. The signature is DER encoded, as
    `openssl dgst -sha256 -sign` writes it, and the key is an X9.63 point (65 bytes: 04 | X | Y). */
bool verifySignature (const juce::MemoryBlock& message, const juce::MemoryBlock& signature,
                      const std::vector<std::uint8_t>& publicKey);

/** Reads a lindra-update.json: { "payload": base64 (JSON), "signature": base64 (DER) }.
    Returns the release only if the payload is signed with publicKey and complete; otherwise
    error says why. */
std::optional<Release> parseManifest (const juce::String& manifestJson, const std::vector<std::uint8_t>& publicKey,
                                      juce::String& error);

/** Lower-case hex SHA-256 of a file, or an empty string if it can't be read. */
juce::String sha256OfFile (const juce::File&);

/** CFBundleShortVersionString of a bundle (Lindra.component etc.), or an empty string. */
juce::String bundleVersion (const juce::File& bundle);

/** Unpacks a downloaded and verified release zip and installs Lindra.component and Lindra.vst3,
    plus Lindra.app if it is already installed. Each bundle is unpacked next to the plug-in folders
    and swapped in with a rename, so a failure leaves the installed version as it was. A host that
    has the old version loaded keeps running it until it is restarted. */
bool installFromZip (const juce::File& zip, const Release&, const InstallTargets&, juce::String& error);
} // namespace lindra::update
