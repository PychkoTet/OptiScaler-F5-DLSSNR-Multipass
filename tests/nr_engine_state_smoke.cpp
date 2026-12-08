// x64 MSVC: cl /std:c++20 /EHsc /W4 /O2 /I. /IOptiScaler tests/nr_engine_state_smoke.cpp
// The engine set's runtime state (OptiScaler/dlssnr/DlssNr_Engine.h) with a real folder on disk and no plugin: a
// refused GPU or folder is looked at once (not at every call, with a warning each), a folder put there later is found
// when the player turns Neural Rendering off and on or chooses the set again, the checked weights number is the one the
// plugin is given, and the Kernels page's list says the card's reason before the folder's.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#define NR_ENGINE_HOST_TEST
static int g_warns = 0, g_errors = 0;
#define LOG_INFO(...) ((void) 0)
#define LOG_WARN(...) (++g_warns)
#define LOG_ERROR(...) (++g_errors)

#include "../OptiScaler/dlssnr/DlssNr_Engine.h"

#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
using namespace DlssNr;

static int failures = 0;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

static std::string Hex(uint32_t v)
{
    char text[16];
    snprintf(text, sizeof text, "%08X", v);
    return text;
}

// The worker ends on its own (files read, plugin missing); a Shutdown while it runs cancels it instead
static void WaitForCheck()
{
    for (int i = 0; i < 500 && Engine::Checking(); ++i)
        Sleep(10);
}

int main()
{
    std::error_code ec;
    const fs::path os = fs::temp_directory_path() / "nr_engine_state_smoke";
    fs::remove_all(os, ec);
    const fs::path root = os / "nr_kernels";
    const std::string setName = "NVFP4 (RTX 50)", int8Name = "INT8 (RTX 30+)";

    // One small file per weights number; the sizes and CRC32 are real so the check could pass
    const std::string content = "twelve bytes";
    const uint32_t crc =
        EngineRules::Crc32Update(0xFFFFFFFFu, (const uint8_t*) content.data(), content.size()) ^ 0xFFFFFFFFu;
    const auto writeSet = [&](const std::string& name, const char* engine, const char* weights, const char* file)
    {
        fs::create_directories(root / name, ec);
        std::ofstream out(root / name / "set.txt", std::ios::binary);
        out << "format=2\r\nname=" << name << "\r\nengine=" << engine << "\r\nengine_dll=nr_engine.dll\r\n"
            << "files_from=nvfp4\r\nhost_version=v0.10.3.2\r\n"
            << weights << "file.1=" << file << "|" << content.size() << "|" << Hex(crc) << "\r\n";
    };
    writeSet(setName, "nvfp4", "weights.Original=0\r\nweights.2xPass=10\r\n", "a.bin");
    writeSet(int8Name, "int8", "weights.Original=1\r\n", "int8/b.bin");

    // B1: a card that can never run the set. Looked at once; the same call again does not read, warn or move anything
    Engine::SetAdapter("NVIDIA GeForce RTX 4070", 0x10DE);
    Engine::OnLatch(setName, root, "");
    CHECK(g_warns == 1 && Engine::EngineSetLatched());
    for (int i = 0; i < 5; ++i)
        Engine::OnLatch(setName, root, "");
    CHECK(g_warns == 1);
    CHECK(Engine::CheckedWeightsNumber() == 0);
    Engine::OnLatch(setName, root, "2xPass"); // other weights: looked at again, once
    CHECK(g_warns == 2 && Engine::CheckedWeightsNumber() == 10);
    Engine::OnLatch(setName, root, "2xPass");
    Engine::OnLatch(setName, root, "2xPass");
    CHECK(g_warns == 2 && Engine::CheckedWeightsNumber() == 10);
    CHECK(!Engine::Checking() && !Engine::NeedsRetry()); // a card refusal is not something a folder fixes

    // The folder is missing (the same, on a card that can run it): also looked at once
    Engine::SetAdapter("NVIDIA GeForce RTX 5070 Ti", 0x10DE);
    Engine::Shutdown();
    g_warns = 0;
    Engine::OnLatch(setName, root, "");
    CHECK(g_warns == 1 && Engine::NeedsRetry() && !Engine::Checking());
    for (int i = 0; i < 5; ++i)
        Engine::OnLatch(setName, root, "");
    CHECK(g_warns == 1);

    // M-S5: the folder is put there while the game runs. Without the flip nothing moves; with it (or Retry) it is read
    fs::create_directories(os / "nvfp4", ec);
    {
        std::ofstream out(os / "nvfp4" / "a.bin", std::ios::binary);
        out << content;
    }
    Engine::OnLatch(setName, root, "");
    CHECK(Engine::NeedsRetry() && Engine::Input().filesRefusal.size() > 0); // nothing asked to look again
    Engine::OnLatch(setName, root, "", Engine::NeedsRetry());               // the flip of the switch
    CHECK(Engine::Input().filesRefusal.empty());
    WaitForCheck(); // the files matched, the plugin does not exist
    CHECK(!Engine::Checking() && Engine::Input().dllFailed && Engine::NeedsRetry());
    // Choosing the same set again (the menu calls Retry) looks once more; a plugin that is still missing fails again
    Engine::OnLatch(setName, root, "");
    Engine::Retry();
    WaitForCheck();
    CHECK(!Engine::Checking() && Engine::Input().dllFailed);

    // A check that is cut short (the game closes, the set changes) ends the skip: Checking never stays true
    Engine::OnLatch(setName, root, "", true);
    Engine::Shutdown();
    CHECK(!Engine::Checking());
    Engine::OnLatch(setName, root, "", true);
    Engine::OnLatch(int8Name, root, ""); // another set while the first may still be reading
    Engine::Shutdown();
    CHECK(!Engine::Checking());

    // Model B files (INT8 sets): checked apart from Model A's, in the set's own folder. A damaged or missing one is
    // Preset B's fault alone; a set without the keys is checked exactly as before.
    {
        const std::string abName = "INT8 A+B";
        fs::create_directories(root / abName / "modelB", ec);
        fs::create_directories(os / "nvfp4" / "int8", ec);
        const auto put = [&](const fs::path& file, const std::string& text)
        {
            std::ofstream out(file, std::ios::binary);
            out << text;
        };
        put(os / "nvfp4" / "int8" / "b.bin", content);
        put(root / abName / "modelB" / "plan", content);
        put(root / abName / "modelB" / "records.bin", content);
        put(root / abName / "set.txt",
            "format=2\r\nname=" + abName + "\r\nengine=int8\r\nengine_dll=nr_engine.dll\r\n"
            "files_from=nvfp4\r\nhost_version=v0.10.3.2\r\nweights.Original=1\r\n"
            "file.1=int8/b.bin|" + std::to_string(content.size()) + "|" + Hex(crc) + "\r\n"
            "model_b=3\r\n"
            "fileb.1=modelB/plan|" + std::to_string(content.size()) + "|" + Hex(crc) + "\r\n"
            "fileb.2=modelB/records.bin|" + std::to_string(content.size()) + "|" + Hex(crc) + "\r\n");
        Engine::SetAdapter("NVIDIA GeForce RTX 5070 Ti", 0x10DE);
        Engine::Shutdown();
        Engine::OnLatch(abName, root, "");
        WaitForCheck();
        // all files fine, no plugin to load here: Model A's files and Model B's both passed
        CHECK(Engine::Input().damagedFile.empty() && Engine::Input().modelBFile.empty() && Engine::Input().dllFailed);
        CHECK(Engine::Input().totalBytes == 3 * content.size());
        // one of Model B's files is damaged: Preset B's line names it, Model A's check is not touched
        put(root / abName / "modelB" / "records.bin", "twelve bytez");
        Engine::OnLatch(abName, root, "", true);
        WaitForCheck();
        CHECK(Engine::Input().damagedFile.empty() && Engine::Input().modelBFile == "records.bin");
        CHECK(Engine::NeedsRetry());
        // missing: the same
        fs::remove(root / abName / "modelB" / "records.bin", ec);
        Engine::OnLatch(abName, root, "", true);
        WaitForCheck();
        CHECK(Engine::Input().damagedFile.empty() && Engine::Input().modelBFile == "records.bin");
        // Model A's file damaged: Model A's line, Model B is not looked at
        put(os / "nvfp4" / "int8" / "b.bin", "twelve bytez");
        Engine::OnLatch(abName, root, "", true);
        WaitForCheck();
        CHECK(Engine::Input().damagedFile == "b.bin" && Engine::Input().modelBFile.empty());
        // the same files in a set without the Model B keys: nothing about Model B anywhere
        put(os / "nvfp4" / "int8" / "b.bin", content);
        writeSet(int8Name, "int8", "weights.Original=1\r\n", "int8/b.bin");
        Engine::OnLatch(int8Name, root, "");
        WaitForCheck();
        CHECK(Engine::Input().modelBFile.empty() && !Engine::Input().modelBReady);
        CHECK(Engine::Input().totalBytes == content.size());
        CHECK(Engine::KeyPart() == "|e=0"); // no plugin here: not verified
        // Default and the legacy 3 follow the DLL's version, told from outside
        Engine::SetModelDll(true);
        CHECK(Engine::Route().DllHasSmall());
        Engine::SetModelDll(false);
        CHECK(!Engine::Route().DllHasSmall());
        fs::remove_all(os / "nvfp4" / "int8", ec); // the page's list below expects the INT8 folder to be another version
    }

    // The page's list: the card's reason first, the folder's after, none when it can run
    Engine::SetAdapter("NVIDIA GeForce RTX 5070 Ti", 0x10DE);
    {
        const auto ok = Engine::Inspect(root, setName, "", "NVIDIA GeForce RTX 5070 Ti", 0x10DE);
        CHECK(ok.engine && !ok.greyed);
        const auto card = Engine::Inspect(root, setName, "", "NVIDIA GeForce RTX 4070", 0x10DE);
        CHECK(card.greyed && card.gpuReason && card.filesLine == "NVFP4 needs an RTX 50 GPU (this is RTX 40)");
        const auto folder =
            Engine::Inspect(root, int8Name, "", "NVIDIA GeForce RTX 4070", 0x10DE); // INT8 runs on RTX 40
        CHECK(folder.greyed && !folder.gpuReason &&
              folder.filesLine.rfind("The nvfp4 folder is another version", 0) == 0);
        const auto both = Engine::Inspect(root, int8Name, "", "NVIDIA GeForce RTX 2070",
                                          0x10DE); // no card reason wins over the folder's
        CHECK(both.greyed && both.gpuReason && both.filesLine == "INT8 needs an RTX 30 or newer GPU (this is RTX 20)");
        const auto other = Engine::Inspect(root, setName, "", "AMD Radeon RX 7900", 0x1002);
        CHECK(other.greyed && other.gpuReason);
    }

    Engine::Shutdown();
    fs::remove_all(os, ec);
    printf(failures ? "nr_engine_state_smoke: %d FAILED\n" : "nr_engine_state_smoke: OK\n", failures);
    return failures ? 1 : 0;
}
