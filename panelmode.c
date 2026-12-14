/*
 * PanelMode - use a PowerBook G4's flat panel at its native resolution
 * (AmigaOS 4.1, ATI Radeon).
 *
 * The Radeon's flat panel registers hold the size of the built-in panel
 * (FP_HORZ_STRETCH bits 16-24: width / 8 - 1; FP_VERT_STRETCH bits
 * 12-22: height - 1; seen on a PowerBook5,7: 0x06B308E4 and 0x06383AAB,
 * 1440 x 900).  PanelMode reads them and
 *
 *   PanelMode                   prints the size
 *   PanelMode MONITOR=file      makes the monitor file (DEVS:Monitors/
 *                               Radeon) offer that mode: adds the tooltype
 *                               MODE=<w>x<h>@60 and raises HSYNCMAX to
 *                               60000 if it is lower.  Writes the icon
 *                               only if something changes.  Run it before
 *                               LoadMonDrvs.
 *   PanelMode PREFS [DEPTH=n]   runs C:BuildScreenModePrefs <w> <h> <n>
 *                               DEFAULT (n = 16 unless given).  Run it
 *                               after LoadMonDrvs, before IPrefs.
 *
 * Return code 5 (WARN) if there is no panel (no Radeon, the LVDS output
 * is off, or the size makes no sense), so that a script can fall back:
 *
 *   C:PanelMode >NIL: PREFS
 *   If WARN
 *     C:BuildScreenModePrefs 800 600 16 DEFAULT
 *   EndIf
 *
 * These only read the graphics chip.  One switch writes to it:
 *
 *   PanelMode NOSCALE           turns the panel scaler off (clears the
 *                               enable bits and the ratios in the two
 *                               registers, keeps the size fields), so
 *                               that the current mode is shown pixel for
 *                               pixel.  A stopgap for a machine whose
 *                               size fields are wrong, where every
 *                               scaled mode is cut off: set the panel's
 *                               real mode by hand and run this after
 *                               Workbench has opened its screen.  The
 *                               driver sets the scaler again at the
 *                               next mode change.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <exec/exec.h>
#include <dos/dos.h>
#include <expansion/pci.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/expansion.h>
#include <proto/icon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char __attribute__((used)) verstag[] = "$VER: PanelMode 1.1 (14.12.2026)";

#define FP_HORZ_STRETCH 0x028c
#define FP_VERT_STRETCH 0x0290
#define LVDS_GEN_CNTL   0x02d0
#define LVDS_ON         0x00000001
#define HSYNC_NEEDED    60000

static uint32 swap(uint32 v)
{
    return v >> 24 | (v >> 8 & 0xff00) | (v << 8 & 0xff0000) | v << 24;
}

static int sane(uint32 h, uint32 v, int *w, int *ht)
{
    *w = ((h >> 16 & 0x1ff) + 1) * 8;
    *ht = (v >> 12 & 0x7ff) + 1;
    return *w >= 640 && *w <= 2560 && *ht >= 480 && *ht <= 1600 && *w > *ht;
}

/* the panel's size from the first ATI device with a register aperture;
   1 if there is a panel */
static int noscale;

static int panel_size(int *w, int *h, int verbose)
{
    struct Library *eb = IExec->OpenLibrary("expansion.library", 50);
    struct PCIIFace *ipci = eb ? (struct PCIIFace *)IExec->GetInterface(eb, "pci", 1, NULL) : NULL;
    struct PCIDevice *dev;
    int found = 0;

    if (ipci && (dev = ipci->FindDeviceTags(FDT_VendorID, 0x1002, TAG_DONE))) {
        struct PCIResourceRange *r = dev->GetResourceRange(2);
        if (r && r->BaseAddress && r->Size >= 0x1000) {
            volatile uint32 *m = (volatile uint32 *)r->BaseAddress;
            uint32 hs = m[FP_HORZ_STRETCH / 4], vs = m[FP_VERT_STRETCH / 4];
            uint32 lv = m[LVDS_GEN_CNTL / 4];
            int swapped = 0;
            /* the driver may run the aperture in either byte order */
            if (!sane(hs, vs, w, h)) {
                hs = swap(hs);
                vs = swap(vs);
                lv = swap(lv);
                swapped = 1;
            }
            if (verbose)
                printf("FP_HORZ_STRETCH %08lx FP_VERT_STRETCH %08lx LVDS_GEN_CNTL %08lx\n",
                       (unsigned long)hs, (unsigned long)vs, (unsigned long)lv);
            found = sane(hs, vs, w, h) && (lv & LVDS_ON);
            if (found && noscale) {
                uint32 nh = hs & 0x01ff0000, nv = vs & 0x007ff000;

                m[FP_HORZ_STRETCH / 4] = swapped ? swap(nh) : nh;
                m[FP_VERT_STRETCH / 4] = swapped ? swap(nv) : nv;
                printf("scaler off: FP_HORZ_STRETCH %08lx -> %08lx, FP_VERT_STRETCH %08lx -> %08lx\n",
                       (unsigned long)hs, (unsigned long)nh, (unsigned long)vs, (unsigned long)nv);
            }
        }
        if (r)
            dev->FreeResourceRange(r);
        ipci->FreeDevice(dev);
    }
    if (ipci)
        IExec->DropInterface((struct Interface *)ipci);
    if (eb)
        IExec->CloseLibrary(eb);
    return found;
}

/* make the monitor file offer the mode; 0 = fine, else a return code */
static int set_monitor(const char *file, int w, int h)
{
    struct Library *IconBase = IExec->OpenLibrary("icon.library", 50);
    struct IconIFace *IIcon = IconBase ?
        (struct IconIFace *)IExec->GetInterface(IconBase, "main", 1, NULL) : NULL;
    struct DiskObject *dobj = NULL;
    STRPTR *old, *tt = NULL;
    char mode[40], hsync[40];
    int n = 0, i, have_mode = 0, changed = 0, rc = RETURN_ERROR;

    if (!IIcon || !(dobj = IIcon->GetDiskObject(file))) {
        printf("PanelMode: can't read the icon of %s\n", file);
        goto out;
    }
    snprintf(mode, sizeof(mode), "MODE=%dx%d@60", w, h);
    snprintf(hsync, sizeof(hsync), "HSYNCMAX=%d", HSYNC_NEEDED);
    old = dobj->do_ToolTypes;
    while (old && old[n])
        n++;
    if (!(tt = calloc(n + 2, sizeof(*tt))))
        goto out;
    for (i = 0; i < n; i++) {
        tt[i] = old[i];
        if (strcasecmp(old[i], mode) == 0)
            have_mode = 1;
        else if (strncasecmp(old[i], "HSYNCMAX=", 9) == 0 && atoi(old[i] + 9) < HSYNC_NEEDED) {
            printf("%s: %s -> %s\n", file, old[i], hsync);
            tt[i] = hsync;
            changed = 1;
        }
    }
    if (!have_mode) {
        printf("%s: adding %s\n", file, mode);
        tt[n] = mode;
        changed = 1;
    }
    if (!changed) {
        printf("%s already offers %dx%d\n", file, w, h);
        rc = RETURN_OK;
        goto out;
    }
    dobj->do_ToolTypes = tt;
    if (IIcon->PutDiskObject(file, dobj))
        rc = RETURN_OK;
    else
        printf("PanelMode: can't write the icon of %s\n", file);
    dobj->do_ToolTypes = old;
out:
    free(tt);
    if (dobj)
        IIcon->FreeDiskObject(dobj);
    if (IIcon)
        IExec->DropInterface((struct Interface *)IIcon);
    if (IconBase)
        IExec->CloseLibrary(IconBase);
    return rc;
}

int main(void)
{
    LONG args[4] = { 0, 0, 0, 0 };
    struct RDArgs *rda = IDOS->ReadArgs("MONITOR/K,PREFS/S,DEPTH/K/N,NOSCALE/S", args, NULL);
    int w = 0, h = 0, rc = RETURN_OK;

    if (!rda) {
        IDOS->PrintFault(IDOS->IoErr(), "PanelMode");
        return RETURN_FAIL;
    }
    noscale = args[3] != 0;
    if (!panel_size(&w, &h, !args[0] && !args[1] && !args[3])) {
        printf("PanelMode: no flat panel found\n");
        rc = RETURN_WARN;
    } else {
        printf("panel %d x %d\n", w, h);
        if (args[0])
            rc = set_monitor((const char *)args[0], w, h);
        if (args[1] && rc == RETURN_OK) {
            char cmd[96];
            int depth = args[2] ? *(LONG *)args[2] : 16;
            snprintf(cmd, sizeof(cmd), "C:BuildScreenModePrefs %d %d %d DEFAULT", w, h, depth);
            if (IDOS->SystemTags(cmd, TAG_DONE) != 0) {
                printf("PanelMode: %s failed\n", cmd);
                rc = RETURN_WARN;
            }
        }
    }
    IDOS->FreeArgs(rda);
    return rc;
}
