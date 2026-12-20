/* SPDX-License-Identifier: ISC
 *
 * hen-reload: asks the running kaiHEN to replace itself and RO with the ones
 * in sdmc:/kaihen/bin, without a restart of the console (hen/README.md,
 * "Reloading HEN"). Start it from hbmenu with no game running.
 *
 *   A   reload (asked for twice, so that one press does nothing)
 *   B   back to hbmenu, before a reload only
 *
 * After a reload every session that this program got from the old HEN is
 * gone: its files and its service manager. So it writes nothing afterwards,
 * and it leaves to the HOME Menu, not to hbmenu. HEN itself writes the
 * result to sdmc:/kaihen/hen-reload.txt.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <switch.h>

#include <kaihen.h>

static PadState pad;

static const char *phaseName(u32 phase) {
    switch (phase) {
    case HenReloadPhase_None: return "none asked for";
    case HenReloadPhase_Waiting: return "waiting for the running application to close";
    case HenReloadPhase_Running: return "the old HEN is starting the new one";
    case HenReloadPhase_Failed: return "FAILED";
    case HenReloadPhase_Plugins: return "the new HEN is starting the plugins";
    case HenReloadPhase_Finished: return "finished";
    default: return "?";
    }
}

static const char *stageName(u32 stage) {
    switch (stage) {
    case HenReloadStage_None: return "none";
    case HenReloadStage_CheckRo: return "checking RO (too old: restart the console)";
    case HenReloadStage_StartProcess: return "reading the file and starting the new HEN";
    case HenReloadStage_HandOver: return "handing over to the new HEN";
    case HenReloadStage_CheckIdle: return "checking that no application was started";
    case HenReloadStage_LayeredFs: return "taking LayeredFS out of FS";
    case HenReloadStage_Plugins: return "stopping the plugins";
    case HenReloadStage_SwitchRo: return "pointing RO at the new HEN";
    case HenReloadStage_Finish: return "finishing";
    case HenReloadStage_ReplaceRo: return "replacing RO";
    default: return "?";
    }
}

static void show(const HenReloadStatus *s) {
    printf("  %s; step: %s; result 0x%x; reloads since the console started: %u\n",
           phaseName(s->phase), stageName(s->stage), s->result, s->reload_count);
    consoleUpdate(NULL);
}

static void fileLine(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0)
        printf("  %s: %lld bytes\n", path, (long long)st.st_size);
    else
        printf("  %s: NOT THERE\n", path);
}

/* Waits for a press of one of the buttons and returns it; zero when the
 * system asks the program to close. */
static u64 waitButton(u64 buttons) {
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad) & buttons;
        if (down) return down;
        consoleUpdate(NULL);
    }
    return 0;
}

/* To the HOME Menu at once: the loader's sessions are the old HEN's. */
static void leaveToHome(void) {
    consoleExit(NULL);
    svcExitProcess();
    __builtin_unreachable();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    printf("hen-reload: replaces the running kaiHEN and RO with the files on the card.\n\n");

    Service ro, hen;
    Result rc = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(rc)) rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_FAILED(rc)) {
        printf("No session with kaiHEN (0x%x). Start this from hbmenu.\n\nB: back\n", rc);
        waitButton(HidNpadButton_B | HidNpadButton_Plus);
        consoleExit(NULL);
        return 0;
    }

    HenStatus status;
    memset(&status, 0, sizeof status);
    rc = henGetStatus(&hen, &status);
    printf("The running HEN: protocol %u (0x%x)\n", (unsigned)status.protocol_version, rc);
    HenReloadStatus before;
    memset(&before, 0, sizeof before);
    rc = henGetReloadStatus(&hen, &before);
    if (R_FAILED(rc)) {
        printf("\nThis HEN cannot reload (0x%x): it is older than the reload.\n"
               "Restart the console once with the new files; later updates can reload.\n\nB: back\n", rc);
        waitButton(HidNpadButton_B | HidNpadButton_Plus);
        serviceClose(&hen);
        consoleExit(NULL);
        return 0;
    }
    printf("The last reload:\n");
    show(&before);
    printf("The files to load:\n");
    fileLine("sdmc:/kaihen/bin/hen/main");
    fileLine("sdmc:/kaihen/bin/ro/main");
    printf("\nAfter a reload this program leaves to the HOME Menu.\n"
           "If a game was played from a USB drive or from the PC since the console\n"
           "started, mods stay off after the reload until the console restarts.\n"
           "If the reload fails at \"replacing RO\", the console must be restarted.\n\n"
           "A: reload    B: back to hbmenu\n");
    if (waitButton(HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus) != HidNpadButton_A) {
        serviceClose(&hen);
        consoleExit(NULL);
        return 0;
    }
    printf("A again to reload, B to go back.\n");
    if (waitButton(HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus) != HidNpadButton_A) {
        serviceClose(&hen);
        consoleExit(NULL);
        return 0;
    }

    Service fresh;
    memset(&fresh, 0, sizeof fresh);
    rc = henReloadFromApplication(&hen, &fresh);
    if (R_FAILED(rc)) {
        printf("\nThe reload was not started (0x%x). Nothing changed.\n\nB: back to hbmenu\n", rc);
        waitButton(HidNpadButton_B | HidNpadButton_Plus);
        serviceClose(&hen);
        consoleExit(NULL);
        return 0;
    }
    printf("\nReloading. Do not close this program.\n");
    consoleUpdate(NULL);

    /* The old HEN answers until it exits. */
    HenReloadStatus now, shown;
    memset(&shown, 0xff, sizeof shown);
    bool failed_early = false;
    for (int tick = 0; tick < 1200; tick++) {      /* at most 2 minutes */
        rc = henGetReloadStatus(&hen, &now);
        if (R_FAILED(rc)) break;                   /* the old HEN is gone */
        if (now.phase != shown.phase || now.stage != shown.stage) {
            shown = now;
            show(&now);
        }
        if (now.phase == HenReloadPhase_Failed) { failed_early = true; break; }
        if (now.phase == HenReloadPhase_Plugins || now.phase == HenReloadPhase_Finished) break;
        svcSleepThread(100000000ull);
    }
    if (failed_early) {
        /* The old HEN goes on, and so do this program's sessions. */
        printf("\nThe reload failed before anything changed: the old HEN goes on.\n\nB: back to hbmenu\n");
        serviceClose(&fresh);
        waitButton(HidNpadButton_B | HidNpadButton_Plus);
        serviceClose(&hen);
        consoleExit(NULL);
        return 0;
    }

    /* Only the new HEN answers on the new session; the request waits until
     * it has started, and fails when the session closed with the reload. */
    printf("  the old HEN has handed over; waiting for the new one\n");
    consoleUpdate(NULL);
    bool finished = false;
    for (int tick = 0; tick < 600; tick++) {       /* at most a minute more */
        rc = henGetReloadStatus(&fresh, &now);
        if (R_FAILED(rc)) break;
        if (now.phase != shown.phase || now.stage != shown.stage) {
            shown = now;
            show(&now);
        }
        if (now.phase == HenReloadPhase_Finished) { finished = true; break; }
        if (now.phase == HenReloadPhase_Failed) break;
        svcSleepThread(100000000ull);
    }
    if (finished) {
        printf("\nDone: the new HEN runs (%u plugins started, %u failed).\n",
               now.plugins_started, now.plugins_failed);
        if (now.stage == HenReloadStage_ReplaceRo && now.result)
            printf("RO was NOT replaced (0x%x): the old RO still runs.\n", now.result);
    } else if (R_FAILED(rc)) {
        printf("\nThe new HEN does not answer (0x%x). If hbmenu does not open\n"
               "afterwards, restart the console.\n", rc);
    } else {
        printf("\nThe reload did not finish. If hbmenu does not open afterwards,\n"
               "restart the console.\n");
    }
    printf("The result is also in sdmc:/kaihen/hen-reload.txt.\n\nA: leave to the HOME Menu\n");
    waitButton(HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus);
    leaveToHome();
    return 0;
}
