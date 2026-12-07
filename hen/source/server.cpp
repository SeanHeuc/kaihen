// SPDX-License-Identifier: GPL-2.0-only
#include <cstring>
#include <new>
#include <switch/arm/counter.h>
#include "server.hpp"
#include "log.hpp"
#include "plugin_image.hpp"
#include "../../common/sd_writer.hpp"

namespace {

/// The service space that HEN registers mig:usr in.
constexpr u32 MigrationServiceSpace = 1;
/// How long the loop sleeps when no request is waiting.
constexpr u64 IdleSleepNs = 1000000;
/// How long a plugin action waits for a game launch or the installation of
/// LayeredFS to finish.
constexpr u64 ActionWaitNs = 10000000000;
/// How many process IDs after HEN's own can belong to the plugins that the
/// bootstrap started.
constexpr u64 StartupProcessRange = 128;
constexpr size_t PluginStatusCapacity = 4096;

bool validPluginName(const HenPluginName& name) {
    return name.name[0] && std::memchr(name.name, '\0', sizeof(name.name)) &&
        !std::strpbrk(name.name, "/\\:");
}

bool isRequest(u32 type) {
    return type == CmifCommandType_Request || type == CmifCommandType_RequestWithContext;
}

bool hasBuffers(const HipcMetadata& meta) {
    return meta.num_send_statics || meta.num_recv_statics || meta.num_send_buffers ||
        meta.num_recv_buffers || meta.num_exch_buffers;
}

} // namespace

HenServer::HenServer() : layeredfs_(game_, sm_proxy_), launcher_(game_, sm_proxy_) {}

HenServer::~HenServer() {
    // The installation's SD filesystem and RO session came through the FS
    // root and SM session: release them first.
    layeredfs_.closeInstallation();
    ounce::closeHandle(&fs_root_);
    ounce::closeHandle(&sm_session_);
    if (settings_ready_) {
        setsysExit();
    }
    for (Handle& session : sessions_) {
        ounce::closeHandle(&session);
    }
    for (Handle& session : homebrew_sessions_) {
        ounce::closeHandle(&session);
    }
    for (Handle& process : homebrew_processes_) {
        ounce::closeHandle(&process);
    }
    ounce::closeHandle(&port_);
    for (PluginRecord& plugin : plugins_) {
        ounce::closeHandle(&plugin.control_session);
    }
}

Result HenServer::initialize() {
    status_.protocol_version = HEN_PROTOCOL_VERSION;
    Result rc = svcGetProcessId(&status_.process_id, CUR_PROCESS_HANDLE);
    if (R_SUCCEEDED(rc)) {
        rc = setsysInitialize();
        settings_ready_ = R_SUCCEEDED(rc);
    }
    if (R_SUCCEEDED(rc)) {
        rc = smRegisterServiceInSpace(&port_, MigrationServiceSpace, smEncodeName("mig:usr"),
                                      false, MaxSessions);
    }
    status_.initialization_result = rc;
    return rc;
}

//-----------------------------------------------------------------------------
// The loop
//-----------------------------------------------------------------------------

Result HenServer::run() {
    for (;;) {
        WaitList waits;
        collectWaits(waits);

        std::memset(armGetTls(), 0, ounce::MessageSize);
        s32 index = -1;
        const Result rc = svcReplyAndReceive(&index, waits.handles, waits.count,
                                             INVALID_HANDLE, 0);
        if (index < 0 || index >= waits.count) {
            if (rc == KERNELRESULT(TimedOut)) {
                stepBetweenRequests();
                continue;
            }
            if (R_FAILED(rc)) {
                return rc;
            }
            continue;
        }
        if (R_FAILED(rc) && !(index != waits.port_index && rc == KERNELRESULT(ConnectionClosed))) {
            return rc;
        }

        if (index == waits.port_index) {
            acceptSession();
            continue;
        }
        const SessionRef session = waits.sessions[index];
        if (rc == KERNELRESULT(ConnectionClosed)) {
            closeSession(session);
            continue;
        }
        const Result serve_result = serveSession(session);
        if (R_FAILED(serve_result)) {
            return serve_result;
        }
    }
}

void HenServer::collectWaits(WaitList& waits) const {
    waits.count = 0;
    waits.port_index = -1;
    if (port_ != INVALID_HANDLE) {
        waits.port_index = waits.count;
        waits.handles[waits.count++] = port_;
    }
    for (u32 index = 0; index < MaxSessions; index++) {
        if (sessions_[index] != INVALID_HANDLE) {
            waits.sessions[waits.count] = {SessionKind::Control, index};
            waits.handles[waits.count++] = sessions_[index];
        }
    }
    for (u32 index = 0; index < MaxSessions; index++) {
        if (homebrew_sessions_[index] != INVALID_HANDLE) {
            waits.sessions[waits.count] = {SessionKind::Homebrew, index};
            waits.handles[waits.count++] = homebrew_sessions_[index];
        }
    }
}

/// Advances plugin actions, LayeredFS and game arming between incoming
/// requests. An action that starts a plugin has the Loader gate and FS's
/// memory to itself.
void HenServer::stepBetweenRequests() {
    if (!startup_plugins_found_ && game_.started()) {
        findStartupPlugins();
    }
    stepPluginAction();
    if (!launcher_.ownsGate() && layeredfs_.step()) {
        game_.step();
    }
    svcSleepThread(IdleSleepNs);
}

void HenServer::acceptSession() {
    Handle session = INVALID_HANDLE;
    if (R_FAILED(svcAcceptSession(&session, port_))) {
        return;
    }
    for (Handle& available : sessions_) {
        if (available == INVALID_HANDLE) {
            available = session;
            return;
        }
    }
    svcCloseHandle(session);
}

/// Answers the request that the session sent.
Result HenServer::serveSession(SessionRef session) {
    const ReceivedRequest request = receiveRequest();
    if (request.type == CmifCommandType_Close) {
        closeSession(session);
        return 0;
    }

    CommandReply reply = serveRequest(request, session);
    if (!reply.keeps_request_handles) {
        for (u32 index = 0; index < request.num_copy_handles; index++) {
            svcCloseHandle(request.copy_handles[index]);
        }
    }

    void* message = armGetTls();
    const u32 num_copy_handles = reply.copy_handle != INVALID_HANDLE ? 1 : 0;
    ounce::writeReply(message, reply.result, reply.data, reply.data_size,
                      &reply.copy_handle, num_copy_handles);
    const Result rc = ounce::sendReply(sessionHandle(session));
    if (reply.close_copy_after_send) {
        ounce::closeHandle(&reply.copy_handle);
    }
    if (rc == KERNELRESULT(ConnectionClosed)) {
        closeSession(session);
        return 0;
    }
    return rc;
}

Handle& HenServer::sessionHandle(SessionRef session) {
    return session.kind == SessionKind::Homebrew ? homebrew_sessions_[session.index]
                                                 : sessions_[session.index];
}

void HenServer::closeSession(SessionRef session) {
    ounce::closeHandle(&sessionHandle(session));
    if (session.kind == SessionKind::Homebrew) {
        ounce::closeHandle(&homebrew_processes_[session.index]);
    }
}

//-----------------------------------------------------------------------------
// Requests
//-----------------------------------------------------------------------------

/// Copies the request out of the message buffer. A request that is not
/// accepted still has its handles, so that they can be closed.
HenServer::ReceivedRequest HenServer::receiveRequest() const {
    void* message = armGetTls();
    const ounce::CmifRequest parsed = ounce::parseRequest(message);
    const HipcMetadata& meta = parsed.hipc.meta;

    ReceivedRequest request = {};
    request.type = meta.type;
    request.num_copy_handles = meta.num_copy_handles < MaxCopyHandles ? meta.num_copy_handles
                                                                      : MaxCopyHandles;
    for (u32 index = 0; index < request.num_copy_handles; index++) {
        request.copy_handles[index] = parsed.hipc.data.copy_handles[index];
    }
    // HEN takes no moved handles; close them now.
    for (u32 index = 0; index < meta.num_move_handles; index++) {
        svcCloseHandle(parsed.hipc.data.move_handles[index]);
    }

    request.accepted = parsed.valid && !hasBuffers(meta) && !meta.num_move_handles;
    if (request.accepted) {
        request.command_id = parsed.command_id;
        request.data_size = parsed.data_size < sizeof(request.data) ? parsed.data_size
                                                                    : sizeof(request.data);
        std::memcpy(request.data, parsed.data, request.data_size);
    }
    return request;
}

/// Answers a request. The status commands answer on both kinds of session;
/// the others on one kind only. Anything else is BadInput.
HenServer::CommandReply HenServer::serveRequest(const ReceivedRequest& request,
                                                SessionRef session) {
    CommandReply reply;
    if (!request.accepted) {
        return reply;
    }
    if (request.type == CmifCommandType_Control &&
        request.command_id == ounce::CmifControl_QueryPointerBufferSize) {
        // HEN has no pointer buffer.
        const u16 pointer_buffer_size = 0;
        reply.result = 0;
        reply.setData(pointer_buffer_size);
        return reply;
    }
    if (!isRequest(request.type)) {
        return reply;
    }

    switch (request.command_id) {
    case HenControlCommand_GetStatus:
        if (!request.num_copy_handles) {
            reply.result = 0;
            reply.setData(status_);
        }
        hen::logWrite("control status request");
        return reply;
    case HenControlCommand_GetGameStatus:
        if (!request.num_copy_handles) {
            reply.result = 0;
            reply.setData(game_.status());
        }
        hen::logWrite("control game-status request");
        return reply;
    case HenControlCommand_GetApplicationLaunchStatus:
        if (!request.num_copy_handles) {
            reply.result = 0;
            reply.setData(layeredfs_.launchStatus());
        }
        return reply;
    default:
        break;
    }

    if (session.kind == SessionKind::Control) {
        serveControlCommand(request, reply);
    } else {
        serveHomebrewCommand(request, session.index, reply);
    }
    return reply;
}

/// The commands of the bootstrap's control session.
void HenServer::serveControlCommand(const ReceivedRequest& request, CommandReply& reply) {
    const u32 copies = request.num_copy_handles;
    const Handle* handles = request.copy_handles;

    hen::logWrite("control cmd=%u copies=%u data=%u",
                  static_cast<unsigned>(request.command_id),
                  static_cast<unsigned>(copies),
                  static_cast<unsigned>(request.data_size));
    switch (request.command_id) {
    case HenControlCommand_ConfigureGame:
        if (!copies && request.data_size >= sizeof(HenGameConfig)) {
            HenGameConfig configuration;
            std::memcpy(&configuration, request.data, sizeof(configuration));
            reply.result = game_.configure(configuration);
        }
        break;
    case HenControlCommand_AdoptGameHandles0:
        if (copies == 8) {
            reply.result = game_.adoptHandles0(handles);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_AdoptGameHandles1:
        if (copies == 7) {
            reply.result = game_.adoptHandles1(handles);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_AdoptLoaderRoot:
        if (copies == 1) {
            reply.result = game_.adoptLoaderRoot(handles[0]);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_StartGameArm:
        if (copies == 1 && fs_root_ != INVALID_HANDLE) {
            reply.result = startGameArm(handles[0]);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_CreateHomebrewSession:
        if (copies == 1) {
            reply.result = createHomebrewSession(handles[0], &reply.copy_handle);
            reply.close_copy_after_send = R_SUCCEEDED(reply.result);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_AdoptFilesystemRoot:
        if (copies == 1) {
            reply.result = adoptFilesystemRoot(handles[0]);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_AdoptServiceManager:
        if (copies == 1) {
            reply.result = adoptServiceManager(handles[0]);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_ReleaseControlPort:
        if (!copies) {
            reply.result = releaseControlPort();
        }
        break;
    case HenControlCommand_CreateServiceManagerSession:
        // A plugin's SM session, on the proxy as a homebrew program's is.
        if (!copies) {
            reply.result = sm_proxy_.openSession(&reply.copy_handle);
            reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_CloneFilesystemRoot:
        // A plugin's FS root: a session of its own, not HEN's root.
        if (!copies && fs_root_ != INVALID_HANDLE) {
            reply.result = cmifCloneCurrentObject(fs_root_, &reply.copy_handle);
            reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        }
        break;
    case HenControlCommand_GetLayeredFsStatus:
        if (!copies) {
            reply.result = 0;
            reply.setData(layeredfs_.status());
        }
        break;
    case HenControlCommand_AdoptPlugin:
        if (copies == 1 && request.data_size >= sizeof(HenPluginRecord)) {
            HenPluginRecord plugin;
            std::memcpy(&plugin, request.data, sizeof(plugin));
            reply.result = adoptPlugin(plugin, handles[0]);
            reply.keeps_request_handles = R_SUCCEEDED(reply.result);
        }
        break;
    default:
        reply.result = KAIHEN_RESULT_UNKNOWN_COMMAND;
        break;
    }
    hen::logWrite("control cmd=%u result=0x%08x",
                  static_cast<unsigned>(request.command_id),
                  static_cast<unsigned>(reply.result));
}

/// The commands of a homebrew process's session.
void HenServer::serveHomebrewCommand(const ReceivedRequest& request, u32 index,
                                     CommandReply& reply) {
    if (request.num_copy_handles) {
        return;
    }

    switch (request.command_id) {
    case HenHomebrewCommand_GetFilesystemRoot:
        if (fs_root_ == INVALID_HANDLE) {
            reply.result = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
            break;
        }
        reply.result = cmifCloneCurrentObject(fs_root_, &reply.copy_handle);
        reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        break;
    case HenHomebrewCommand_GetLayeredFsStatus:
        reply.result = 0;
        reply.setData(layeredfs_.status());
        break;
    case HenHomebrewCommand_GetSettingsSession:
        reply.result = cmifCloneCurrentObject(setsysGetServiceSession()->session,
                                              &reply.copy_handle);
        reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        break;
    case HenHomebrewCommand_GetProcessHandle:
        // The process that RO initialized this session for. HEN keeps it.
        reply.result = 0;
        reply.copy_handle = homebrew_processes_[index];
        break;
    case HenHomebrewCommand_GetCurrentGameProcessHandle:
        reply.result = getCurrentGameProcessHandle(&reply.copy_handle);
        break;
    case HenHomebrewCommand_GetFilesystemProcess:
        reply.result = getFilesystemProcess(&reply.copy_handle);
        break;
    case HenHomebrewCommand_GetServiceManager:
        // A session of the program's own on the SM proxy, never the master:
        // SM closes a session after a malformed request, and the master
        // serves every program.
        reply.result = sm_proxy_.openSession(&reply.copy_handle);
        reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        break;
    case HenHomebrewCommand_GetLoaderRoot:
        if (game_.loaderRoot() == INVALID_HANDLE) {
            reply.result = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
            break;
        }
        reply.result = cmifCloneCurrentObject(game_.loaderRoot(), &reply.copy_handle);
        reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        break;
    case HenHomebrewCommand_GetPluginCount:
        removeExitedPlugins();
        reply.result = 0;
        reply.setData(plugin_count_);
        break;
    case HenHomebrewCommand_GetPluginName: {
        u32 plugin = 0;
        if (request.data_size < sizeof(plugin)) {
            break;
        }
        std::memcpy(&plugin, request.data, sizeof(plugin));
        if (plugin >= plugin_count_) {
            reply.result = MAKERESULT(Module_Libnx, LibnxError_NotFound);
            break;
        }
        reply.result = 0;
        reply.setData(plugins_[plugin].name);
        break;
    }
    case HenHomebrewCommand_OpenPlugin: {
        HenPluginName name;
        if (request.data_size < sizeof(name)) {
            break;
        }
        std::memcpy(&name, request.data, sizeof(name));
        removeExitedPlugins();
        reply.result = openPlugin(name, &reply.copy_handle);
        reply.close_copy_after_send = R_SUCCEEDED(reply.result);
        break;
    }
    case HenHomebrewCommand_RunPluginAction: {
        HenPluginActionRequest action;
        if (request.data_size < sizeof(action)) {
            break;
        }
        std::memcpy(&action, request.data, sizeof(action));
        reply.result = requestPluginAction(action);
        break;
    }
    case HenHomebrewCommand_GetPluginActionStatus:
        reply.result = 0;
        reply.setData(pluginActionStatus());
        break;
    case HenHomebrewCommand_GetRunningPluginName: {
        u32 process = 0;
        if (request.data_size < sizeof(process)) {
            break;
        }
        std::memcpy(&process, request.data, sizeof(process));
        if (!process) {
            removeExitedPlugins();
        }
        if (process >= process_count_) {
            reply.result = MAKERESULT(Module_Libnx, LibnxError_NotFound);
            break;
        }
        reply.result = 0;
        reply.setData(processes_[process].name);
        break;
    }
    case HenHomebrewCommand_GetPluginProcess: {
        HenPluginName name;
        if (request.data_size < sizeof(name)) {
            break;
        }
        std::memcpy(&name, request.data, sizeof(name));
        if (!validPluginName(name)) {
            break;
        }
        const PluginProcess* process = findPluginProcess(name);
        HenPluginProcess state = {};
        if (process) {
            state.process_id = process->process_id;
            state.state = !process->process_id ? HenPluginState_Unknown :
                process->closing ? HenPluginState_Closing : HenPluginState_Running;
        }
        reply.result = 0;
        reply.setData(state);
        break;
    }
    default:
        reply.result = KAIHEN_RESULT_UNKNOWN_COMMAND;
        break;
    }
}

//-----------------------------------------------------------------------------
// Control commands
//-----------------------------------------------------------------------------

/// Starts game arming on a clone of HEN's FS root. The game arm closes the
/// bootstrap's process handle once it has started.
Result HenServer::startGameArm(Handle bootstrap_process) {
    Handle root = INVALID_HANDLE;
    Result rc = cmifCloneCurrentObject(fs_root_, &root);
    if (R_FAILED(rc)) {
        return rc;
    }
    hen::logWrite("hen game-arm start pid=%llu",
        static_cast<unsigned long long>(bootstrap_process));
    rc = game_.start(root, bootstrap_process);
    if (R_FAILED(rc)) {
        svcCloseHandle(root);
    }
    return rc;
}

/// Creates a session for a process that RO initialized, and keeps the
/// process handle for GetProcessHandle.
Result HenServer::createHomebrewSession(Handle copied_process, Handle* out_client) {
    for (u32 index = 0; index < MaxSessions; index++) {
        if (homebrew_sessions_[index] != INVALID_HANDLE) {
            continue;
        }
        Handle server = INVALID_HANDLE;
        Handle client = INVALID_HANDLE;
        Result rc = svcCreateSession(&server, &client, 0, 0);
        if (R_SUCCEEDED(rc)) {
            homebrew_sessions_[index] = server;
            homebrew_processes_[index] = copied_process;
            *out_client = client;
        }
        return rc;
    }
    return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
}

Result HenServer::adoptFilesystemRoot(Handle copied_root) {
    if (fs_root_ != INVALID_HANDLE) {
        return MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
    }
    fs_root_ = copied_root;
    launcher_.setFilesystemRoot(fs_root_);

    // The configuration is read once, before game arming, LayeredFS and the
    // log sink start. A file that cannot be read leaves the defaults.
    KaihenConfigProblems problems;
    if (R_FAILED(loadKaihenConfig(fs_root_, &config_, &problems)))
        config_ = KaihenConfig{};
    hen::logConfigure(copied_root, config_.log_sd);
    hen::logWrite("hen fs-root 0x%x", static_cast<unsigned>(copied_root));
    layeredfs_.setFilesystemRoot(fs_root_);
    layeredfs_.setConfig(config_);
    game_.setOverrideButton(config_.hbloader_override_button);
    return 0;
}

Result HenServer::adoptServiceManager(Handle copied_session) {
    if (sm_session_ != INVALID_HANDLE) {
        return MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
    }
    sm_session_ = copied_session;
    sm_proxy_.setMaster(sm_session_);
    layeredfs_.setServiceManager(sm_session_);
    launcher_.setServiceManager(sm_session_);
    return 0;
}

Result HenServer::releaseControlPort() {
    if (port_ == INVALID_HANDLE) {
        return 0;
    }
    const Result rc = smUnregisterServiceInSpace(MigrationServiceSpace, smEncodeName("mig:usr"));
    if (R_FAILED(rc)) {
        return rc;
    }
    ounce::closeHandle(&port_);
    return 0;
}

Result HenServer::adoptPlugin(const HenPluginRecord& plugin, Handle control_session) {
    const HenPluginName& name = plugin.name;
    if (!name.name[0] || !std::memchr(name.name, '\0', sizeof(name.name))) {
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
    for (u32 index = 0; index < plugin_count_; index++) {
        if (!std::strcmp(plugins_[index].name.name, name.name)) {
            return MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
        }
    }
    if (plugin_count_ == HEN_MAX_PLUGINS) {
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }
    plugins_[plugin_count_++] = {name, plugin.process_id, control_session};
    return 0;
}

//-----------------------------------------------------------------------------
// Homebrew commands
//-----------------------------------------------------------------------------

/// Returns HEN's retained handle only when it belongs to the application
/// that pm:dmnt currently reports. The IPC reply makes the caller's COPY.
Result HenServer::getCurrentGameProcessHandle(Handle* out_process) {
    *out_process = INVALID_HANDLE;
    // PM may not answer while a plugin's launch holds Loader.
    if (!serviceIsActive(pmdmntGetServiceSession()) || launcher_.ownsGate()) {
        return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    }

    u64 current_pid = 0;
    Result result = pmdmntGetApplicationProcessId(&current_pid);
    if (R_FAILED(result)) return result;
    if (!current_pid) return MAKERESULT(Module_Libnx, LibnxError_NotFound);

    for (u32 index = 0; index < MaxSessions; index++) {
        if (homebrew_sessions_[index] == INVALID_HANDLE ||
            homebrew_processes_[index] == INVALID_HANDLE) {
            continue;
        }

        u64 retained_pid = 0;
        result = svcGetProcessId(&retained_pid, homebrew_processes_[index]);
        if (R_SUCCEEDED(result) && retained_pid == current_pid) {
            *out_process = homebrew_processes_[index];
            return 0;
        }
    }
    return MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

/// Returns HEN's FS process handle, so that a plugin or a program can use
/// RO's FS patch commands (kaihen/patch.h). Every HEN client gets it, as it
/// gets FS's root and Loader's root. HEN keeps the handle; the IPC reply
/// makes the caller's COPY.
Result HenServer::getFilesystemProcess(Handle* out_process) {
    *out_process = game_.filesystemProcessHandle();
    if (*out_process == INVALID_HANDLE) {
        return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    }
    return 0;
}

/// Asks the named plugin for a new client session.
Result HenServer::openPlugin(const HenPluginName& name, Handle* out_session) {
    if (!std::memchr(name.name, '\0', sizeof(name.name))) {
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
    for (u32 index = 0; index < plugin_count_; index++) {
        if (std::strcmp(plugins_[index].name.name, name.name)) {
            continue;
        }
        Service control = {};
        serviceCreate(&control, plugins_[index].control_session);
        control.own_handle = false;
        const Result rc = serviceDispatch(&control, HEN_PLUGIN_CONTROL_CREATE_SESSION,
            .out_handle_attrs = {SfOutHandleAttr_HipcCopy},
            .out_handles = out_session,
        );
        // The plugin closed its control session, so it no longer serves.
        if (rc == KERNELRESULT(ConnectionClosed)) {
            removePlugin(index);
            return MAKERESULT(Module_Libnx, LibnxError_NotFound);
        }
        return rc;
    }
    return MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

void HenServer::removePlugin(u32 index) {
    ounce::closeHandle(&plugins_[index].control_session);
    plugin_count_--;
    for (u32 next = index; next < plugin_count_; next++) {
        plugins_[next] = plugins_[next + 1];
    }
    plugins_[plugin_count_] = {};
}

/// Stops listing the plugins whose process has exited. It runs before the
/// count is returned and before a plugin is opened, so a list read between
/// the two can still name a plugin that exits in the meantime.
void HenServer::removeExitedPlugins() {
    // PM may not answer while a launch holds Loader. The list is then
    // brought up to date by a later request.
    if (launcher_.ownsGate() || game_.holdsLoader()) {
        return;
    }
    for (u32 index = plugin_count_; index > 0; index--) {
        if (!game_.processExists(plugins_[index - 1].process_id)) {
            removePlugin(index - 1);
        }
    }
    for (u32 index = process_count_; index > 0; index--) {
        const PluginProcess process = processes_[index - 1];
        if (process.process_id && !game_.processExists(process.process_id)) {
            removePluginProcess(process.name);
        }
    }
}

//-----------------------------------------------------------------------------
// Plugin actions
//-----------------------------------------------------------------------------

void HenServer::addPluginProcess(const HenPluginName& name, u64 process_id) {
    if (process_count_ < MaxPluginProcesses) {
        PluginProcess& process = processes_[process_count_++];
        process = {};
        process.name = name;
        process.process_id = process_id;
    }
}

void HenServer::removePluginProcess(const HenPluginName& name) {
    PluginProcess* process = findPluginProcess(name);
    if (!process) {
        return;
    }
    ounce::closeHandle(&process->closing_control);
    const u32 index = static_cast<u32>(process - processes_);
    process_count_--;
    for (u32 next = index; next < process_count_; next++) {
        processes_[next] = processes_[next + 1];
    }
    processes_[process_count_] = {};
}

HenServer::PluginProcess* HenServer::findPluginProcess(const HenPluginName& name) {
    for (u32 index = 0; index < process_count_; index++) {
        if (!std::strcmp(processes_[index].name.name, name.name)) {
            return &processes_[index];
        }
    }
    return nullptr;
}

/// Finds the processes of the plugins that the bootstrap started. It told
/// HEN only about those with a service. The others have HEN's program ID and
/// process IDs after HEN's, in the order of plugin-status.txt. When some have
/// exited already, the order does not say which are left: their IDs stay zero.
void HenServer::findStartupPlugins() {
    startup_plugins_found_ = true;
    for (u32 index = 0; index < plugin_count_; index++) {
        addPluginProcess(plugins_[index].name, plugins_[index].process_id);
    }

    u64 own_program = 0;
    if (R_FAILED(svcGetInfo(&own_program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0))) {
        return;
    }
    u64 found[MaxPluginProcesses];
    u32 found_count = 0;
    for (u64 id = status_.process_id + 1;
         id <= status_.process_id + StartupProcessRange && found_count < MaxPluginProcesses; id++) {
        bool listed = false;
        for (u32 index = 0; index < plugin_count_; index++) {
            listed = listed || plugins_[index].process_id == id;
        }
        u64 program = 0;
        if (!listed && game_.processExists(id) &&
            R_SUCCEEDED(pmdmntGetProgramId(&program, id)) && program == own_program) {
            found[found_count++] = id;
        }
    }
    if (!found_count) {
        return;
    }

    char* text = new (std::nothrow) char[PluginStatusCapacity];
    if (!text) {
        return;
    }
    SdReader reader;
    u64 size = 0;
    u64 count = 0;
    if (R_SUCCEEDED(reader.begin(fs_root_, "/kaihen/plugin-status.txt", &size)) &&
        R_FAILED(reader.read(text, PluginStatusCapacity, &count))) {
        count = 0;
    }
    const u32 first = process_count_;
    const char* cursor = text;
    HenPluginName name = {};
    while (ounce::nextStartedPlugin(&cursor, text + count, name.name, sizeof(name.name))) {
        if (!findPluginProcess(name)) {
            addPluginProcess(name, 0);
        }
    }
    delete[] text;
    if (process_count_ - first == found_count) {
        for (u32 index = 0; index < found_count; index++) {
            processes_[first + index].process_id = found[index];
        }
    }
}

Result HenServer::requestPluginAction(const HenPluginActionRequest& request) {
    if (!validPluginName(request.name) || request.action < HenPluginAction_Start ||
        request.action > HenPluginAction_ForceRestart || !std::strcmp(request.name.name, "layeredfs")) {
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
    if (!startup_plugins_found_) {
        return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    }
    if (launcher_.busy() || action_status_.phase == HenPluginActionPhase_Waiting) {
        return KAIHEN_RESULT_PLUGIN_BUSY;
    }
    removeExitedPlugins();
    const PluginProcess* process = findPluginProcess(request.name);
    if (process && !process->process_id) {
        return KAIHEN_RESULT_PLUGIN_UNKNOWN;
    }
    if (request.action == HenPluginAction_Start && process) {
        return MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
    }
    const bool starts = PluginLauncher::startsPlugin(request.action);
    if (!starts && !process) {
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    }
    if (starts && !process && process_count_ == MaxPluginProcesses) {
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }
    action_ = request;
    action_status_ = {};
    action_status_.phase = HenPluginActionPhase_Waiting;
    action_deadline_ = armGetSystemTick() + armNsToTicks(ActionWaitNs);
    return 0;
}

HenPluginActionStatus HenServer::pluginActionStatus() const {
    HenPluginActionStatus status = action_status_;
    if (launcher_.busy()) {
        status.stage = launcher_.stage();
    }
    return status;
}

void HenServer::stepPluginAction() {
    PluginLauncher::Outcome outcome;
    if (launcher_.takeOutcome(&outcome)) {
        finishPluginAction(outcome);
        return;
    }
    if (action_status_.phase != HenPluginActionPhase_Waiting) {
        return;
    }
    // Stopping needs no Loader gate.
    if (!PluginLauncher::startsPlugin(action_.action) ||
        (game_.gateIsFree() && layeredfs_.canPause())) {
        beginPluginAction();
    } else if (armGetSystemTick() >= action_deadline_) {
        action_status_.phase = HenPluginActionPhase_Finished;
        action_status_.result = KAIHEN_RESULT_PLUGIN_BUSY;
    }
}

/// Takes the plugin out of the service list, so that nothing opens it while
/// it stops, and starts the action's thread.
void HenServer::beginPluginAction() {
    PluginLauncher::Request request = {};
    request.name = action_.name;
    request.action = static_cast<HenPluginAction>(action_.action);
    request.old_control = INVALID_HANDLE;
    if (PluginProcess* process = findPluginProcess(action_.name)) {
        request.old_process = process->process_id;
        request.old_closing = process->closing;
        request.old_control = process->closing_control;
        process->closing_control = INVALID_HANDLE;
    }
    for (u32 index = 0; index < plugin_count_; index++) {
        if (!std::strcmp(plugins_[index].name.name, action_.name.name)) {
            request.old_control = plugins_[index].control_session;
            plugins_[index].control_session = INVALID_HANDLE;
            removePlugin(index);
            break;
        }
    }
    action_status_.phase = HenPluginActionPhase_Running;
    const Result rc = launcher_.begin(request);
    if (R_FAILED(rc)) {
        PluginLauncher::Outcome outcome = {};
        outcome.request = request;
        outcome.result = rc;
        outcome.new_control = INVALID_HANDLE;
        finishPluginAction(outcome);
    }
}

void HenServer::finishPluginAction(const PluginLauncher::Outcome& outcome) {
    const PluginLauncher::Request& request = outcome.request;
    if (outcome.stopped) {
        removePluginProcess(request.name);
    } else if (outcome.closing || request.old_closing) {
        Handle control = request.old_control;
        if (PluginProcess* process = findPluginProcess(request.name)) {
            process->closing = true;
            process->closing_control = control;
        } else {
            ounce::closeHandle(&control);
        }
    } else if (request.old_control != INVALID_HANDLE) {
        // The old process still runs: list its service again.
        if (R_FAILED(adoptPlugin({request.name, request.old_process}, request.old_control))) {
            svcCloseHandle(request.old_control);
        }
    }

    u32 state = HenPluginOutcome_None;
    if (outcome.new_process) {
        addPluginProcess(request.name, outcome.new_process);
        state = outcome.ready ? HenPluginOutcome_Running : HenPluginOutcome_NotReady;
        if (outcome.new_control != INVALID_HANDLE) {
            state = HenPluginOutcome_Published;
            if (R_FAILED(adoptPlugin({request.name, outcome.new_process}, outcome.new_control))) {
                svcCloseHandle(outcome.new_control);
                state = HenPluginOutcome_TooManyServices;
            }
        }
    } else if (outcome.stopped) {
        state = HenPluginOutcome_Stopped;
    }
    action_status_.phase = HenPluginActionPhase_Finished;
    action_status_.stage = launcher_.stage();
    action_status_.result = outcome.result;
    action_status_.outcome = state;
    action_status_.process_id = outcome.new_process;
}
