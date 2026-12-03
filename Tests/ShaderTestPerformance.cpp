#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#undef OPAQUE
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "MingEngine/Engine/Application/App.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Input/InputSystem.hpp"
#include "MingEngine/Engine/Window/WindowSystem.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"
#include "MingEngine/Editor/EditorNode.hpp"
#include "MingEngine/Editor/EditorCamera.hpp"
#include "MingEngine/Editor/UI/EditorUI.hpp"
#include "MingEngine/Editor/UI/Panels/ViewportPanel.hpp"
#include "MingEngine/Editor/UI/Panels/OutputPanel.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Engine/Application/Main_Windows.cpp"

namespace
{
std::array<double, 13> starts = {};
std::array<double, 13> durations = {};
ID3D11Device* device = nullptr;

double Now()
{
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(counter.QuadPart) / frequency.QuadPart;
}

void Require(bool condition, char const* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

int Sample(DWORD processID, DWORD threadID, std::filesystem::path const& output, double seconds)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, FALSE, processID);
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, threadID);
    Require(process != nullptr && thread != nullptr, "Cannot open profile target");
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS);
    Require(SymInitialize(process, nullptr, TRUE) == TRUE, "Cannot initialize symbols");
    struct SampleRow
    {
        double time;
        double suspendedMs;
        std::vector<DWORD64> addresses;
    };
    std::vector<SampleRow> samples;
    samples.reserve(static_cast<size_t>(seconds * 250));
    double const deadline = Now() + seconds;
    unsigned jitter = 12345;
    while (Now() < deadline && WaitForSingleObject(process, 0) != WAIT_OBJECT_0)
    {
        SampleRow row = { Now(), 0.0, {} };
        row.addresses.reserve(96);
        double const suspendStart = Now();
        if (SuspendThread(thread) == static_cast<DWORD>(-1))
        {
            break;
        }
        CONTEXT context = {};
        context.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(thread, &context))
        {
            STACKFRAME64 frame = {};
            frame.AddrPC = { context.Rip, 0, AddrModeFlat };
            frame.AddrStack = { context.Rsp, 0, AddrModeFlat };
            frame.AddrFrame = { context.Rbp, 0, AddrModeFlat };
            row.addresses.push_back(context.Rip);
            for (int depth = 0; depth < 95; ++depth)
            {
                if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr,
                    SymFunctionTableAccess64, SymGetModuleBase64, nullptr) || frame.AddrPC.Offset == 0)
                {
                    break;
                }
                row.addresses.push_back(frame.AddrPC.Offset);
            }
        }
        ResumeThread(thread);
        row.suspendedMs = (Now() - suspendStart) * 1000.0;
        samples.push_back(std::move(row));
        jitter = jitter * 1664525u + 1013904223u;
        std::this_thread::sleep_for(std::chrono::milliseconds(4 + jitter % 5));
    }
    std::map<DWORD64, std::string> names;
    std::ofstream csv(output);
    csv << "qpc_seconds,suspended_ms,stack\n";
    csv.precision(12);
    for (auto const& row : samples)
    {
        csv << row.time << ',' << row.suspendedMs << ",\"";
        for (DWORD64 address : row.addresses)
        {
            auto found = names.find(address);
            if (found == names.end())
            {
                alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME] = {};
                auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
                symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
                symbol->MaxNameLen = MAX_SYM_NAME;
                DWORD64 displacement = 0;
                IMAGEHLP_MODULE64 module = {};
                module.SizeOfStruct = sizeof(module);
                SymGetModuleInfo64(process, address, &module);
                std::string name = module.ModuleName;
                name += '!';
                if (SymFromAddr(process, address, &displacement, symbol))
                {
                    name += symbol->Name;
                }
                else
                {
                    char hex[32];
                    std::snprintf(hex, sizeof(hex), "0x%llx", address);
                    name += hex;
                }
                found = names.emplace(address, name).first;
            }
            csv << found->second << ';';
        }
        csv << "\"\n";
    }
    Require(csv.good(), "Cannot write samples");
    SymCleanup(process);
    CloseHandle(thread);
    CloseHandle(process);
    return 0;
}

void QueueKey(InputSystem* input, int key, bool pressed)
{
    InputEvent event;
    event.m_type = InputEventType::Key;
    event.m_keyCode = key;
    event.m_pressed = pressed;
    input->AddInputEvent(event);
}

void Navigation(App& app, bool active)
{
    auto* view = EditorNode::Get()->m_editorUI->GetPanel<ViewportPanel>().GetSceneView();
    InputEvent event;
    event.m_type = InputEventType::MouseButton;
    event.m_mouseButton = GLFW_MOUSE_BUTTON_RIGHT;
    event.m_pressed = active;
    event.m_position = view->GetSize() * 0.5f;
    view->GuiInput(event);
    app.RunFrame();
    Require(EditorNode::Get()->IsSceneNavigationActive() == active, "Navigation state mismatch");
}

void Warmup(App& app, bool background)
{
    double const deadline = Now() + 120.0;
    double stableSince = Now();
    double const required = background ? 5.0 : 15.0;
    while (Now() - stableSince < required && Now() < deadline && !app.IsQuitting())
    {
        app.RunFrame();
        if (!background && !app.GetEngine()->m_inputSystem->IsWindowFocused())
        {
            stableSince = Now();
        }
    }
    Require(!app.IsQuitting() && (background || app.GetEngine()->m_inputSystem->IsWindowFocused())
        && Now() - stableSince >= required, "Warmup failed");
}

int Evaluate(std::filesystem::path const& project, std::filesystem::path const& output,
    double seconds, int repeats, bool sample, bool manual, bool background)
{
    std::filesystem::create_directories(output);
    MingRunConfig config;
    config.mode = MingRunMode::Editor;
    config.projectPath = project;
    App app(config);
    app.Startup();
    Require(!app.IsQuitting(), "Editor startup failed");
    auto* window = app.GetEngine()->m_windowSystem->GetGLFWWindow();
    if (!background)
    {
        glfwRestoreWindow(window);
    }
    glfwSetWindowSize(window, 1600, 900);
    glfwShowWindow(window);
    double deadline = Now() + 60.0;
    while ((!EditorNode::Get()->HasScene() || EditorNode::Get()->IsCheckingProject()) && Now() < deadline)
    {
        app.RunFrame();
    }
    Require(EditorNode::Get()->HasScene() && !EditorNode::Get()->IsCheckingProject(), "Scene import timeout");
    std::printf("WINDOW_READY pid=%lu; warmup=%s\n", GetCurrentProcessId(), background ? "background 5s" : "foreground 15s");
    std::fflush(stdout);
    auto* editor = EditorNode::Get();
    auto* camera = editor->GetEditorCamera();
    editor->GetSelection().Clear();
    camera->ResetView();
    Warmup(app, background);
    Vector3 const initialPosition = camera->GetLocalPosition();
    EulerAngles const initialOrientation = camera->GetLocalOrientation();
    auto* view = editor->m_editorUI->GetPanel<ViewportPanel>().GetSceneView();
    int width, height, fbWidth, fbHeight;
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    std::ofstream metadata(output / "metadata.txt");
    metadata << "pid=" << GetCurrentProcessId() << "\nthread=" << GetCurrentThreadId()
        << "\nwindow=" << width << 'x' << height << "\nframebuffer=" << fbWidth << 'x' << fbHeight
        << "\nviewport=" << view->GetSize().x << 'x' << view->GetSize().y
        << "\nqpc_start=" << Now() << "\nsampled=" << sample << "\nmanual=" << manual
        << "\nbackground=" << background << "\ntrajectory=" << (background ? "direct_camera_v1" : "input_navigation")
        << "\nassembly_configuration=Debug\ndebugger=" << IsDebuggerPresent() << "\n";
    metadata.close();
    ID3D11InfoQueue* infoQueue = nullptr;
    if (device != nullptr)
    {
        device->QueryInterface(__uuidof(ID3D11InfoQueue), reinterpret_cast<void**>(&infoQueue));
    }
    UINT64 const initialMessages = infoQueue != nullptr ? infoQueue->GetNumStoredMessages() : 0;
    size_t const initialOutputMessages = editor->m_editorUI->GetPanel<OutputPanel>().GetMessageCount();
    PROCESS_INFORMATION sampler = {};
    if (sample)
    {
        wchar_t executable[32768];
        GetModuleFileNameW(nullptr, executable, 32768);
        std::wstring command = L"\"" + std::wstring(executable) + L"\" --sample "
            + std::to_wstring(GetCurrentProcessId()) + L" " + std::to_wstring(GetCurrentThreadId())
            + L" \"" + (output / "samples.csv").wstring() + L"\" "
            + std::to_wstring(std::min(20.0, seconds * (manual ? 1 : 3) * repeats));
        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        Require(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, nullptr, &startup, &sampler) == TRUE, "Cannot start sampler");
        std::ofstream(output / "sampler.pid") << sampler.dwProcessId;
    }
    struct Frame
    {
        int repeat;
        int scenario;
        double time;
        double interval;
        double elapsed;
        std::array<double, 13> stages;
        bool focused;
        bool minimized;
        Vector3 position;
        EulerAngles orientation;
        IntVec2 delta;
    };
    std::vector<Frame> frames;
    frames.reserve(static_cast<size_t>(seconds * repeats * 3 * 500));
    auto* input = app.GetEngine()->m_inputSystem;
    int focusRetries = 0;
    std::ofstream csv(output / "frames.csv");
    csv.precision(12);
    csv << "repeat,scenario,qpc_seconds,interval_ms,frame_ms,begin_ms,update_ms,render_ms,end_ms,scene_ms,gizmos_ms,render_server_ms,present_ms,canvas_prepare_ms,viewport_render_ms,graph_execute_ms,node_process_ms,layout_ms,focused,x,y,z,yaw,pitch,mouse_x,mouse_y,minimized\n";
    auto saveFrames = [&](size_t first)
    {
        for (size_t i = first; i < frames.size(); ++i)
        {
            auto const& frame = frames[i];
            csv << frame.repeat << ',' << (manual ? 3 : frame.scenario) << ',' << frame.time << ',' << frame.interval << ',' << frame.elapsed;
            for (double stage : frame.stages)
            {
                csv << ',' << stage;
            }
            csv << ',' << frame.focused << ',' << frame.position.x << ',' << frame.position.y << ',' << frame.position.z
                << ',' << frame.orientation.m_yawDegrees << ',' << frame.orientation.m_pitchDegrees
                << ',' << frame.delta.x << ',' << frame.delta.y << ',' << frame.minimized << '\n';
        }
        csv.flush();
        Require(csv.good(), "Cannot save frame evidence");
    };
    for (int repeat = 0; repeat < repeats; ++repeat)
    {
        for (int scenario = 0; scenario < (manual ? 1 : 3); ++scenario)
        {
            camera->SetLocalPosition(initialPosition);
            camera->SetLocalOrientation(initialOrientation);
            if (!background)
            {
                Navigation(app, !manual && scenario != 0);
            }
            size_t const phaseStart = frames.size();
            bool lostFocus = false;
            double const begin = Now();
            double previous = begin;
            double previousMotion = begin;
            double motionRemainder = 0.0;
            int lastKey = 0;
            double nextProgress = 5.0;
            while (Now() - begin < seconds && !app.IsQuitting())
            {
                double const time = Now();
                double const elapsed = time - begin;
                if (background && !manual)
                {
                    float const offset = static_cast<float>(0.75 - std::abs(std::fmod(elapsed, 1.5) - 0.75));
                    if (scenario == 1)
                    {
                        camera->SetLocalPosition(initialPosition + Vector3(offset * 4.f, 0.f, 0.f));
                    }
                    if (scenario == 2)
                    {
                        EulerAngles orientation = initialOrientation;
                        orientation.m_yawDegrees += offset * 20.f;
                        camera->SetLocalOrientation(orientation);
                    }
                }
                if (!background && !manual && scenario == 1)
                {
                    int const key = static_cast<int>(elapsed / 0.75) % 2 == 0 ? 'D' : 'A';
                    if (key != lastKey)
                    {
                        if (lastKey != 0)
                        {
                            QueueKey(input, lastKey, false);
                        }
                        QueueKey(input, key, true);
                        lastKey = key;
                    }
                }
                if (!background && !manual && scenario == 2)
                {
                    InputEvent motion;
                    motion.m_type = InputEventType::MouseMotion;
                    motion.m_position = view->GetGlobalPosition() + view->GetSize() * 0.5f;
                    float const direction = static_cast<int>(elapsed / 0.75) % 2 == 0 ? 1.f : -1.f;
                    motionRemainder += direction * 120.0 * (time - previousMotion);
                    int const pixels = static_cast<int>(motionRemainder);
                    motionRemainder -= pixels;
                    motion.m_relative.x = static_cast<float>(pixels);
                    input->AddInputEvent(motion);
                }
                previousMotion = time;
                durations.fill(0.0);
                app.RunFrame();
                frames.push_back({ repeat, scenario, time, (time - previous) * 1000.0,
                    (Now() - time) * 1000.0, durations, input->IsWindowFocused(), glfwGetWindowAttrib(window, GLFW_ICONIFIED) == GLFW_TRUE, camera->GetLocalPosition(),
                    camera->GetLocalOrientation(), input->GetCursorClientDelta() });
                previous = time;
                if (elapsed >= nextProgress)
                {
                    std::printf("progress repeat=%d scenario=%d seconds=%.1f frames=%zu\n", repeat, scenario, elapsed, frames.size() - phaseStart);
                    std::fflush(stdout);
                    nextProgress += 5.0;
                }
                if (!background && !input->IsWindowFocused())
                {
                    lostFocus = true;
                    break;
                }
            }
            if (lastKey != 0)
            {
                QueueKey(input, lastKey, false);
            }
            if (!background)
            {
                Navigation(app, false);
            }
            if (app.IsQuitting())
            {
                saveFrames(phaseStart);
            }
            Require(!app.IsQuitting(), "Editor closed during capture");
            if (lostFocus)
            {
                frames.resize(phaseStart);
                ++focusRetries;
                Require(focusRetries <= 3, "Repeated focus loss; no valid continuous capture");
                std::printf("retry repeat=%d scenario=%d: focus lost; waiting for stable foreground\n", repeat, scenario);
                std::fflush(stdout);
                Warmup(app, false);
                --scenario;
                continue;
            }
            focusRetries = 0;
            saveFrames(phaseStart);
            std::printf("completed repeat=%d scenario=%d frames=%zu\n", repeat, scenario, frames.size());
            std::fflush(stdout);
        }
    }
    if (sampler.hProcess != nullptr)
    {
        Require(WaitForSingleObject(sampler.hProcess, 60000) == WAIT_OBJECT_0, "Sampler did not finish");
        DWORD exitCode = 1;
        GetExitCodeProcess(sampler.hProcess, &exitCode);
        CloseHandle(sampler.hThread);
        CloseHandle(sampler.hProcess);
        Require(exitCode == 0, "Sampler failed");
    }
    Require(csv.good() && !frames.empty(), "No frame evidence written");
    bool const allFocused = std::all_of(frames.begin(), frames.end(), [](Frame const& frame) { return frame.focused; });
    std::ofstream diagnostics(output / "diagnostics.txt");
    diagnostics << "device_flags=" << (device != nullptr ? device->GetCreationFlags() : 0)
        << "\noutput_messages_before=" << initialOutputMessages
        << "\noutput_messages_after=" << editor->m_editorUI->GetPanel<OutputPanel>().GetMessageCount() << '\n';
    if (infoQueue != nullptr)
    {
        UINT64 const finalMessages = infoQueue->GetNumStoredMessages();
        diagnostics << "d3d_stored_before=" << initialMessages << "\nd3d_stored_after=" << finalMessages
            << "\nd3d_discarded=" << infoQueue->GetNumMessagesDiscardedByMessageCountLimit() << '\n';
        for (UINT64 i = 0; i < finalMessages && i < 20; ++i)
        {
            SIZE_T size = 0;
            infoQueue->GetMessage(i, nullptr, &size);
            std::vector<char> buffer(size);
            auto* message = reinterpret_cast<D3D11_MESSAGE*>(buffer.data());
            if (SUCCEEDED(infoQueue->GetMessage(i, message, &size)))
            {
                diagnostics << "severity=" << message->Severity << " id=" << message->ID << ' ' << message->pDescription << '\n';
            }
        }
        infoQueue->Release();
    }
    camera->SetLocalPosition(initialPosition);
    camera->SetLocalOrientation(initialOrientation);
    app.Shutdown();
    Require(background || allFocused, "Focus lost during capture; saved frames are invalid for foreground comparison");
    std::ofstream(output / "complete.txt") << "capture completed\n";
    return 0;
}
}

void PerformanceBegin(int stage)
{
    starts[stage] = Now();
}

void PerformanceDevice(ID3D11Device* value)
{
    device = value;
}

void PerformanceEnd(int stage)
{
    durations[stage] += (Now() - starts[stage]) * 1000.0;
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        if (argc == 6 && std::wstring(argv[1]) == L"--sample")
        {
            return Sample(std::stoul(argv[2]), std::stoul(argv[3]), argv[4], std::stod(argv[5]));
        }
        Require(argc >= 6, "Usage: executable project output seconds repeats sample [auto|manual] [background]");
        bool const manual = argc > 6 && std::wstring(argv[6]) == L"manual";
        bool const background = argc > 7 && std::wstring(argv[7]) == L"background";
        std::filesystem::current_path(GetExecutableDirectory());
        return Evaluate(std::filesystem::absolute(argv[1]), std::filesystem::absolute(argv[2]),
            std::stod(argv[3]), std::stoi(argv[4]), std::stoi(argv[5]) != 0, manual, background);
    }
    catch (std::exception const& error)
    {
        std::fprintf(stderr, "PERFORMANCE EVALUATION FAILED: %s\n", error.what());
        return 1;
    }
}
