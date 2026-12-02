// Tests for the UPDATE button: version numbers, signatures (also one made with openssl, exactly
// like scripts/publish-release.sh makes them), the signed update information, and whole updates
// from a local "release page" into temporary plug-in folders, including the ways they can fail.
// With --live it does the same against the real release page on GitHub (see runLiveTest).

#include <Security/Security.h>

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include "update/UpdateService.h"

#include <cstdio>

using namespace lindra::update;

namespace
{
int failures = 0;

void expect (bool ok, const juce::String& what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());

    if (! ok)
        ++failures;
}

template <typename Condition>
bool waitFor (Condition condition, int timeoutMs = 30000)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);

    while (! condition())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;

        juce::Thread::sleep (10);
    }

    return true;
}

juce::String run (std::initializer_list<juce::String> arguments, int* exitCode = nullptr)
{
    juce::StringArray command;

    for (const auto& a : arguments)
        command.add (a);

    juce::ChildProcess process;

    if (! process.start (command))
    {
        if (exitCode != nullptr)
            *exitCode = -1;

        return {};
    }

    auto output = process.readAllProcessOutput();
    process.waitForProcessToFinish (60000);

    if (exitCode != nullptr)
        *exitCode = static_cast<int> (process.getExitCode());

    return output;
}

/** An in-memory P-256 key pair (never stored in the keychain). */
struct TestKey
{
    TestKey()
    {
        int bits = 256;
        const auto size = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &bits);
        const void* keys[] = { kSecAttrKeyType, kSecAttrKeySizeInBits };
        const void* values[] = { kSecAttrKeyTypeECSECPrimeRandom, size };
        const auto attributes = CFDictionaryCreate (kCFAllocatorDefault, keys, values, 2,
                                                    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        privateKey = SecKeyCreateRandomKey (attributes, nullptr);
        CFRelease (attributes);
        CFRelease (size);

        if (const auto pub = SecKeyCopyPublicKey (privateKey))
        {
            if (const auto data = SecKeyCopyExternalRepresentation (pub, nullptr))
            {
                const auto* bytes = CFDataGetBytePtr (data);
                publicKey.assign (bytes, bytes + CFDataGetLength (data));
                CFRelease (data);
            }

            CFRelease (pub);
        }
    }

    ~TestKey()
    {
        if (privateKey != nullptr)
            CFRelease (privateKey);
    }

    juce::MemoryBlock sign (const juce::MemoryBlock& message) const
    {
        const auto data = CFDataCreate (kCFAllocatorDefault, static_cast<const UInt8*> (message.getData()),
                                        static_cast<CFIndex> (message.getSize()));
        const auto signature = SecKeyCreateSignature (privateKey, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, data, nullptr);
        juce::MemoryBlock result (CFDataGetBytePtr (signature), static_cast<size_t> (CFDataGetLength (signature)));
        CFRelease (signature);
        CFRelease (data);
        return result;
    }

    SecKeyRef privateKey = nullptr;
    std::vector<std::uint8_t> publicKey;
};

juce::var payloadFor (const juce::String& version, const juce::String& file, const juce::String& sha, juce::int64 size)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("product", "Lindra");
    o->setProperty ("version", version);
    o->setProperty ("tag", "v" + version.upToLastOccurrenceOf (".0", false, false));
    o->setProperty ("file", file);
    o->setProperty ("sha256", sha);
    o->setProperty ("size", size);
    o->setProperty ("notes", juce::String::fromUTF8 ("- En testversion med åäö"));
    return juce::var (o);
}

/** Like lindra-update.json from publish-release.sh. tamper changes the payload after signing. */
juce::String makeManifest (const TestKey& key, const juce::var& payload, bool tamper = false)
{
    auto text = juce::JSON::toString (payload, true);
    const auto signature = key.sign (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));

    if (tamper)
        text = text.replace ("9.9.0", "9.9.1");

    auto* o = new juce::DynamicObject();
    o->setProperty ("payload", juce::Base64::toBase64 (text.toRawUTF8(), text.getNumBytesAsUTF8()));
    o->setProperty ("signature", juce::Base64::toBase64 (signature.getData(), signature.getSize()));
    return juce::JSON::toString (juce::var (o));
}

juce::File makeBundle (const juce::File& folder, const juce::String& name, const juce::String& version)
{
    const auto bundle = folder.getChildFile (name);
    bundle.deleteRecursively();
    bundle.getChildFile ("Contents/MacOS").createDirectory();
    bundle.getChildFile ("Contents/MacOS/Lindra").replaceWithText ("program " + version);
    bundle.getChildFile ("Contents/Info.plist")
        .replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                          "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>"
                          + version + "</string></dict></plist>\n");
    return bundle;
}

/** A release zip laid out like make-release.sh makes it: "Lindra x.y.z/Lindra.component" etc. */
juce::File makeReleaseZip (const juce::File& work, const juce::String& folderVersion, const juce::String& bundleVersion,
                           const juce::File& zip)
{
    const auto folder = work.getChildFile ("Lindra " + folderVersion);
    folder.deleteRecursively();
    folder.createDirectory();

    for (const auto* name : { "Lindra.component", "Lindra.vst3", "Lindra.app" })
        makeBundle (folder, name, bundleVersion);

    zip.getParentDirectory().createDirectory();
    zip.deleteFile();
    run ({ "/usr/bin/ditto", "-c", "-k", "--keepParent", folder.getFullPathName(), zip.getFullPathName() });
    folder.deleteRecursively();
    return zip;
}

/** The layout of a GitHub release page: latest/download/lindra-update.json and download/<tag>/<zip>. */
struct ReleasePage
{
    juce::File root;

    juce::File zipFor (const juce::String& tag, const juce::String& file) const  { return root.getChildFile ("download").getChildFile (tag).getChildFile (file); }

    void publish (const juce::String& manifest) const
    {
        const auto f = root.getChildFile ("latest/download/lindra-update.json");
        f.getParentDirectory().createDirectory();
        f.replaceWithText (manifest);
    }
};

struct Installation
{
    juce::File home;

    InstallTargets targets() const
    {
        return { home.getChildFile ("Library/Audio/Plug-Ins/Components"),
                 home.getChildFile ("Library/Audio/Plug-Ins/VST3"),
                 home.getChildFile ("Applications") };
    }

    void installOld() const
    {
        const auto t = targets();
        makeBundle (t.auFolder, "Lindra.component", "1.0.0");
        makeBundle (t.vst3Folder, "Lindra.vst3", "1.0.0");
        makeBundle (t.appFolder, "Lindra.app", "1.0.0");
    }

    juce::String versions() const
    {
        const auto t = targets();
        return bundleVersion (t.auFolder.getChildFile ("Lindra.component")) + " / "
             + bundleVersion (t.vst3Folder.getChildFile ("Lindra.vst3")) + " / "
             + bundleVersion (t.appFolder.getChildFile ("Lindra.app"));
    }

    bool leftovers() const
    {
        return ! home.getChildFile ("Library/Audio/Plug-Ins").findChildFiles (juce::File::findDirectories, false, ".lindra-update-*").isEmpty();
    }
};

Service::Config configFor (const ReleasePage& page, const TestKey& key, const Installation& installation,
                           const juce::File& settings, const juce::String& currentVersion)
{
    Service::Config c;
    c.feed = juce::URL (page.root).toString (false);
    c.publicKey = key.publicKey;
    c.targets = installation.targets();
    c.settingsFile = settings;
    c.currentVersion = currentVersion;
    return c;
}

Service::Status checkWith (Service& service, int timeoutMs = 30000)
{
    const int before = service.getStatus().checksFinished;
    service.checkNow();
    waitFor ([&] { return service.getStatus().checksFinished > before; }, timeoutMs);
    return service.getStatus();
}

Service::Status installWith (Service& service, int timeoutMs = 30000)
{
    const int before = service.getStatus().installsFinished;
    service.installAvailable();
    waitFor ([&] { return service.getStatus().installsFinished > before; }, timeoutMs);
    return service.getStatus();
}

int summary()
{
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}

/** LindraUpdateTests --live: does what the UPDATE button does, against the real release page and
    with the key built into Lindra, but installs into temporary folders. publish-release.sh runs it
    right after publishing; before the first release it only checks that GitHub answers. */
int runLiveTest()
{
    std::printf ("Lindra update test against the real release page\n");
    auto config = Service::Config::standard();

    if (config.feed.isEmpty())
    {
        expect (false, "a release feed is built in (Source/update/UpdateConfig.h)");
        return summary();
    }

    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("LindraLiveTest-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    const Installation installation { root.getChildFile ("home") };
    installation.installOld();

    config.targets = installation.targets();
    config.settingsFile = root.getChildFile ("Updates.settings");
    config.currentVersion = "1.0.0";   // older than every release, so the newest one is offered
    std::printf ("  %s\n", config.feed.toRawUTF8());

    {
        Service service (std::move (config));
        auto s = checkWith (service, 60000);

        if (s.state == Service::State::idle && s.checkError.contains ("published"))
        {
            expect (true, "GitHub answers, and no release with lindra-update.json is published yet");
        }
        else if (s.state != Service::State::available || s.checkError.isNotEmpty())
        {
            expect (false, "the newest release is found: " + (s.checkError.isNotEmpty() ? s.checkError : juce::String ("no answer")));
        }
        else
        {
            const auto version = s.release.version;
            expect (true, "Lindra " + version + " is found, and its signature matches the key built into Lindra");

            s = installWith (service, 10 * 60 * 1000);
            expect (s.state == Service::State::installed && s.installError.isEmpty(),
                    "Lindra " + version + " downloads from GitHub, its checksum matches and it installs"
                        + (s.installError.isNotEmpty() ? " (" + s.installError + ")" : juce::String()));
            expect (installation.versions() == version + " / " + version + " / " + version,
                    "AU, VST3 and the app in the temporary folders are now " + installation.versions());
            expect (! installation.leftovers(), "no temporary folders are left");
        }
    }

    root.deleteRecursively();
    return summary();
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    if (argc > 1 && juce::String (argv[1]) == "--live")
        return runLiveTest();

    std::printf ("Lindra update tests\n");

    //==============================================================================
    std::printf ("\n1. Version numbers\n");
    expect (isNewerVersion ("1.7.0", "1.6.0"), "1.7.0 is newer than 1.6.0");
    expect (isNewerVersion ("1.10.0", "1.9.2"), "1.10.0 is newer than 1.9.2 (numbers, not text)");
    expect (isNewerVersion ("2.0", "1.9.9"), "2.0 is newer than 1.9.9");
    expect (! isNewerVersion ("1.6.0", "1.6.0"), "the same version is not newer");
    expect (! isNewerVersion ("1.5.9", "1.6.0"), "an older version is not newer");
    expect (! isNewerVersion ("1.7.0-beta", "1.6.0") && ! isNewerVersion ("", "1.6.0") && ! isNewerVersion ("v", "1.6.0"),
            "odd version strings are never newer");

    //==============================================================================
    std::printf ("\n2. Signatures\n");
    const TestKey key, otherKey;
    const juce::MemoryBlock message ("hej", 3);
    const auto signature = key.sign (message);
    expect (key.publicKey.size() == 65 && key.publicKey.front() == 0x04, "the test key has a 65-byte public key");
    expect (verifySignature (message, signature, key.publicKey), "a correct signature is accepted");
    expect (! verifySignature (juce::MemoryBlock ("hej!", 4), signature, key.publicKey), "a changed message is rejected");
    expect (! verifySignature (message, signature, otherKey.publicKey), "a signature from another key is rejected");
    expect (! verifySignature (message, juce::MemoryBlock ("garbage", 7), key.publicKey), "a broken signature is rejected");

    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("LindraUpdateTests-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    root.createDirectory();

    {
        // Exactly the commands scripts/publish-release.sh and make-update-key.sh use
        const auto pem = root.getChildFile ("key.pem"), der = root.getChildFile ("public.der");
        const auto payload = root.getChildFile ("payload.json"), sig = root.getChildFile ("payload.sig");
        payload.replaceWithText ("{\"product\":\"Lindra\",\"version\":\"1.7.0\"}");
        run ({ "/usr/bin/openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", pem.getFullPathName() });
        run ({ "/usr/bin/openssl", "dgst", "-sha256", "-sign", pem.getFullPathName(), "-out", sig.getFullPathName(), payload.getFullPathName() });
        run ({ "/usr/bin/openssl", "ec", "-in", pem.getFullPathName(), "-pubout", "-outform", "DER", "-out", der.getFullPathName() });

        juce::MemoryBlock derBytes, payloadBytes, sigBytes;
        der.loadFileAsData (derBytes);
        payload.loadFileAsData (payloadBytes);
        sig.loadFileAsData (sigBytes);

        std::vector<std::uint8_t> opensslKey;

        if (derBytes.getSize() >= 65)
        {
            const auto* bytes = static_cast<const std::uint8_t*> (derBytes.getData()) + derBytes.getSize() - 65;
            opensslKey.assign (bytes, bytes + 65);
        }

        expect (verifySignature (payloadBytes, sigBytes, opensslKey), "a signature made with openssl is accepted (as publish-release.sh makes them)");
    }

    {
        std::vector<std::uint8_t> builtIn (Service::Config::standard().publicKey);
        expect (builtIn.size() == 65 && builtIn.front() == 0x04, "the key built into Lindra is a valid public key");
        expect (Service::Config::standard().currentVersion == LINDRA_VERSION_STRING, "Lindra compares against its own version (" LINDRA_VERSION_STRING ")");
    }

    //==============================================================================
    std::printf ("\n3. Signed update information\n");
    const juce::String fakeSha ("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    juce::String error;
    const auto good = parseManifest (makeManifest (key, payloadFor ("9.9.0", "Lindra-9.9.0-macOS.zip", fakeSha, 1234)), key.publicKey, error);
    expect (good.has_value() && good->version == "9.9.0" && good->tag == "v9.9" && good->size == 1234
                && good->notes.contains (juce::String::fromUTF8 ("åäö")),
            "a signed lindra-update.json is read, Swedish notes included");
    expect (! parseManifest (makeManifest (otherKey, payloadFor ("9.9.0", "Lindra-9.9.0-macOS.zip", fakeSha, 1234)), key.publicKey, error).has_value(),
            "update information signed with another key is ignored");
    expect (! parseManifest (makeManifest (key, payloadFor ("9.9.0", "Lindra-9.9.0-macOS.zip", fakeSha, 1234), true), key.publicKey, error).has_value(),
            "update information changed after signing is ignored");
    expect (! parseManifest (makeManifest (key, payloadFor ("9.9.0", "../../evil.zip", fakeSha, 1234)), key.publicKey, error).has_value(),
            "a file name with a path in it is refused");
    expect (! parseManifest ("this is not json", key.publicKey, error).has_value(), "garbage is ignored");

    //==============================================================================
    std::printf ("\n4. Checksums\n");
    {
        const auto f = root.getChildFile ("abc.txt");
        f.replaceWithText ("abc");
        expect (sha256OfFile (f) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of \"abc\" is right");
    }

    //==============================================================================
    std::printf ("\n5. A whole update\n");
    const ReleasePage page { root.getChildFile ("releases") };
    const Installation installation { root.getChildFile ("home") };
    const auto settings = root.getChildFile ("Updates.settings");
    const juce::String zipName ("Lindra-9.9.0-macOS.zip");
    const auto zip = makeReleaseZip (root, "9.9.0", "9.9.0", page.zipFor ("v9.9", zipName));
    const auto publishGood = [&] { page.publish (makeManifest (key, payloadFor ("9.9.0", zipName, sha256OfFile (zip), zip.getSize()))); };

    installation.installOld();
    publishGood();

    {
        Service service (configFor (page, key, installation, settings, "1.0.0"));
        auto s = checkWith (service);
        expect (s.state == Service::State::available && s.release.version == "9.9.0" && s.checkError.isEmpty(),
                "the check finds 9.9.0" + (s.checkError.isNotEmpty() ? " (" + s.checkError + ")" : juce::String()));

        s = installWith (service);
        expect (s.state == Service::State::installed && s.installError.isEmpty(),
                "9.9.0 downloads, its signature and checksum match, and it installs" + (s.installError.isNotEmpty() ? " (" + s.installError + ")" : juce::String()));
        expect (installation.versions() == "9.9.0 / 9.9.0 / 9.9.0", "AU, VST3 and the standalone app are replaced: " + installation.versions());
        expect (! installation.leftovers(), "no temporary folders are left in Plug-Ins");
    }

    {
        Service secondHost (configFor (page, key, installation, settings, "1.0.0"));
        expect (checkWith (secondHost).state == Service::State::installed, "a host still running the old version is told to restart instead");
    }

    {
        Service upToDate (configFor (page, key, installation, settings, "9.9.0"));
        const auto s = checkWith (upToDate);
        expect (s.state == Service::State::idle && s.checkError.isEmpty(), "with 9.9.0 running, there is nothing to update");
    }

    {
        Service remembers (configFor (page, key, installation, root.getChildFile ("Remember.settings"), "1.0.0"));
        installation.installOld();
        checkWith (remembers);
        Service later (configFor (page, key, installation, root.getChildFile ("Remember.settings"), "1.0.0"));
        later.showKnownUpdate();
        expect (later.getStatus().state == Service::State::available, "an update found earlier shows at once, without going online");
    }

    //==============================================================================
    std::printf ("\n6. When something is wrong, nothing is changed\n");

    {
        // Same size, one byte different
        juce::MemoryBlock bytes;
        zip.loadFileAsData (bytes);
        const auto damaged = page.zipFor ("v9.9", zipName);
        bytes[bytes.getSize() / 2] = static_cast<char> (bytes[bytes.getSize() / 2] ^ 0x5a);
        damaged.replaceWithData (bytes.getData(), bytes.getSize());

        installation.installOld();
        Service service (configFor (page, key, installation, root.getChildFile ("Damaged.settings"), "1.0.0"));
        checkWith (service);
        const auto s = installWith (service);
        expect (s.state == Service::State::available && s.installError.contains ("damaged"), "a damaged download is refused: " + s.installError);
        expect (installation.versions() == "1.0.0 / 1.0.0 / 1.0.0" && ! installation.leftovers(), "and the installed version is untouched");
    }

    {
        // Signed correctly, but the bundles inside are another version
        const auto wrong = makeReleaseZip (root, "9.9.0", "9.8.0", page.zipFor ("v9.9", zipName));
        page.publish (makeManifest (key, payloadFor ("9.9.0", zipName, sha256OfFile (wrong), wrong.getSize())));

        installation.installOld();
        Service service (configFor (page, key, installation, root.getChildFile ("Wrong.settings"), "1.0.0"));
        checkWith (service);
        const auto s = installWith (service);
        expect (s.state == Service::State::available && s.installError.contains ("9.8.0"), "a zip with the wrong version inside is refused: " + s.installError);
        expect (installation.versions() == "1.0.0 / 1.0.0 / 1.0.0" && ! installation.leftovers(), "and the installed version is untouched");
    }

    {
        page.publish (makeManifest (otherKey, payloadFor ("9.9.0", zipName, fakeSha, 1234)));
        Service service (configFor (page, key, installation, root.getChildFile ("Forged.settings"), "1.0.0"));
        const auto s = checkWith (service);
        expect (s.state == Service::State::idle && s.checkError.isNotEmpty(), "update information signed with another key offers nothing: " + s.checkError);
    }

    {
        Service nothing (configFor (ReleasePage { root.getChildFile ("empty") }, key, installation, root.getChildFile ("Empty.settings"), "1.0.0"));
        const auto s = checkWith (nothing);
        expect (s.state == Service::State::idle && s.checkError.isNotEmpty(), "no release published yet: nothing is offered (" + s.checkError + ")");
    }

    //==============================================================================
    std::printf ("\n7. Settings\n");
    {
        const auto file = root.getChildFile ("Auto.settings");
        {
            Service service (configFor (page, key, installation, file, "1.0.0"));
            expect (service.isAutomaticCheckEnabled(), "automatic checks are on by default");
            service.setAutomaticCheckEnabled (false);
        }
        Service again (configFor (page, key, installation, file, "1.0.0"));
        expect (! again.isAutomaticCheckEnabled(), "turning them off is remembered");

        auto config = configFor (page, key, installation, file, "1.0.0");
        config.feed = {};
        Service off (std::move (config));
        off.checkNow();
        expect (off.getStatus().state == Service::State::notConfigured, "without a release feed there is no update button");
    }

    root.deleteRecursively();
    return summary();
}
