#ifndef LEDIT_CLEAR_PROPERTIES_H
#define LEDIT_CLEAR_PROPERTIES_H

typedef struct
{
    LCell cell;
    char name[MAX_CELL_NAME];
    unsigned long shapes;
    unsigned long properties;
    uint64_t bytes;
} ClearPropCellSummary;

typedef struct
{
    ClearPropCellSummary *cells;
    int cellCount;
    int cellCapacity;
    int scannedCells;
    int skippedLockedCells;
    int skippedBackupCells;
    int skippedOtherCells;
    unsigned long totalShapes;
    unsigned long totalProperties;
    unsigned long lockedLayerProperties;
    uint64_t totalBytes;
} ClearPropScan;

static void ClearPropFormatBytes(uint64_t bytes, char *out, size_t outSize)
{
    if (bytes >= UINT64_C(1048576))
        snprintf(out, outSize, "%.2f MB", (double)bytes / 1048576.0);
    else if (bytes >= UINT64_C(1024))
        snprintf(out, outSize, "%.1f KB", (double)bytes / 1024.0);
    else
        snprintf(out, outSize, "%lu B", (unsigned long)bytes);
}

static int ClearPropConfirmKeyword(const char *input, const char *keyword)
{
    char trimmed[64];
    size_t len;
    if (!input || !keyword)
        return 0;
    while (*input == ' ' || *input == '\t' || *input == '\r' || *input == '\n')
        input++;
    len = strlen(input);
    while (len > 0 && (input[len - 1] == ' ' || input[len - 1] == '\t' ||
                       input[len - 1] == '\r' || input[len - 1] == '\n'))
        len--;
    if (len == 0 || len >= sizeof(trimmed))
        return 0;
    memcpy(trimmed, input, len);
    trimmed[len] = '\0';
    return strcmp(trimmed, keyword) == 0;
}

static int ClearPropIsShapeObject(LObject obj)
{
    LShapeType shape;
    if (!obj)
        return 0;
    shape = LObject_GetShape(obj);
    return shape >= LBox && shape <= LPie;
}

static void ClearPropCountEntity(LEntity entity, unsigned long *propCount, uint64_t *byteCount)
{
    const char *name;
    *propCount = 0;
    *byteCount = 0;
    for (name = LEntity_GetFirstProperty(entity); name != NULL; name = LEntity_GetNextProperty())
    {
        (*propCount)++;
        *byteCount += (uint64_t)LEntity_GetPropertyValueSize(entity, name);
    }
}

/* Collect all property names before deleting so the global iterator is never mutated mid-loop. */
static int ClearPropDeleteEntityProperties(LEntity entity, unsigned long *deletedCount,
                                           unsigned long *failedCount, uint64_t *freedBytes)
{
    const char *name = LEntity_GetFirstProperty(entity);
    char **names = NULL;
    uint64_t *sizes = NULL;
    int count = 0, capacity = 0, i;
    int ok = 1;

    if (!name)
        return 1;

    for (; name != NULL; name = LEntity_GetNextProperty())
    {
        size_t len = strlen(name);
        char *copy;
        if (count == capacity)
        {
            int newCap = capacity ? capacity * 2 : 8;
            char **nextNames = realloc(names, (size_t)newCap * sizeof(*names));
            uint64_t *nextSizes = nextNames ? realloc(sizes, (size_t)newCap * sizeof(*sizes)) : NULL;
            if (!nextNames || !nextSizes)
            {
                if (nextNames)
                    names = nextNames;
                if (nextSizes)
                    sizes = nextSizes;
                ok = 0;
                break;
            }
            names = nextNames;
            sizes = nextSizes;
            capacity = newCap;
        }
        copy = malloc(len + 1);
        if (!copy)
        {
            ok = 0;
            break;
        }
        memcpy(copy, name, len + 1);
        names[count] = copy;
        sizes[count] = (uint64_t)LEntity_GetPropertyValueSize(entity, name);
        count++;
    }

    for (i = 0; i < count; i++)
    {
        if (LEntity_DeleteProperty(entity, names[i]) == LStatusOK)
        {
            (*deletedCount)++;
            *freedBytes += sizes[i];
        }
        else
            (*failedCount)++;
        free(names[i]);
    }
    free(names);
    free(sizes);
    return ok;
}

static int ClearPropAppendCell(ClearPropScan *scan, LCell cell, const char *name,
                               unsigned long shapes, unsigned long props, uint64_t bytes)
{
    ClearPropCellSummary *entry;
    if (scan->cellCount == scan->cellCapacity)
    {
        int newCap = scan->cellCapacity ? scan->cellCapacity * 2 : 32;
        ClearPropCellSummary *next = realloc(scan->cells, (size_t)newCap * sizeof(*next));
        if (!next)
            return 0;
        scan->cells = next;
        scan->cellCapacity = newCap;
    }
    entry = &scan->cells[scan->cellCount++];
    entry->cell = cell;
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    entry->shapes = shapes;
    entry->properties = props;
    entry->bytes = bytes;
    return 1;
}

static int ClearPropScanDesign(LFile file, ClearPropScan *scan)
{
    LCell cell;
    memset(scan, 0, sizeof(*scan));

    for (cell = LCell_GetList(file); cell != NULL; cell = LCell_GetNext(cell))
    {
        MacroUndoTag backup;
        LCellCacheStatus state;
        LLayer layer;
        unsigned long cellShapes = 0, cellProps = 0;
        uint64_t cellBytes = 0;
        char cellName[MAX_CELL_NAME] = "";

        if (ReadMacroUndoTag((LEntity)cell, MACRO_UNDO_BACKUP, &backup) && backup.id == 0)
        {
            scan->skippedBackupCells++;
            continue;
        }
        state = LCell_GetCacheStatus(cell);
        if (LCell_GetFile(cell) != file || LCell_IsFromTdbLib(cell) ||
            LCell_IsTCell(cell) || LCell_IsGenerator(cell) ||
            state == LCellUnresolved || state == LCellCycleBreaker ||
            state == LCellDelayRead || state == LCellReadInProgress ||
            state == LCellDeleted)
        {
            scan->skippedOtherCells++;
            continue;
        }
        if (LCell_GetLock(cell))
        {
            scan->skippedLockedCells++;
            continue;
        }

        scan->scannedCells++;
        for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
        {
            LObject obj;
            int writable;
            if (LLayer_IsDerived(layer))
                continue;
            writable = OutputLayerIsWritable(layer);
            for (obj = LObject_GetList(cell, layer); obj != NULL; obj = LObject_GetNext(obj))
            {
                unsigned long pCount = 0;
                uint64_t pBytes = 0;
                if (!ClearPropIsShapeObject(obj))
                    continue;
                ClearPropCountEntity((LEntity)obj, &pCount, &pBytes);
                if (pCount == 0)
                    continue;
                if (!writable)
                {
                    scan->lockedLayerProperties += pCount;
                    continue;
                }
                cellShapes++;
                cellProps += pCount;
                cellBytes += pBytes;
            }
        }

        if (cellProps > 0)
        {
            LCell_GetName(cell, cellName, sizeof(cellName));
            cellName[MAX_CELL_NAME - 1] = '\0';
            if (!ClearPropAppendCell(scan, cell, cellName[0] ? cellName : "(unnamed)",
                                     cellShapes, cellProps, cellBytes))
            {
                free(scan->cells);
                memset(scan, 0, sizeof(*scan));
                return 0;
            }
            scan->totalShapes += cellShapes;
            scan->totalProperties += cellProps;
            scan->totalBytes += cellBytes;
        }
    }
    return 1;
}

static int ClearPropConfirmPickList(const ClearPropScan *scan)
{
    char (*rows)[MAX_CELL_NAME + 96] = calloc((size_t)scan->cellCount, sizeof(*rows));
    const char **items = calloc((size_t)scan->cellCount + 2, sizeof(*items));
    char continueRow[160];
    int approved = 0;

    if (rows && items)
    {
        int i;
        char totalSizeText[32];
        ClearPropFormatBytes(scan->totalBytes, totalSizeText, sizeof(totalSizeText));
        snprintf(continueRow, sizeof(continueRow),
                 "CONTINUE to final confirmation (%lu props, %s in %d cells)",
                 scan->totalProperties, totalSizeText, scan->cellCount);
        items[0] = "Cancel - do not modify any properties";
        items[1] = continueRow;
        for (i = 0; i < scan->cellCount; i++)
        {
            const ClearPropCellSummary *c = &scan->cells[i];
            char sizeText[32];
            ClearPropFormatBytes(c->bytes, sizeText, sizeof(sizeText));
            snprintf(rows[i], sizeof(rows[i]), "%s   (%lu shapes, %lu props, %s)",
                     c->name, c->shapes, c->properties, sizeText);
            items[i + 2] = rows[i];
        }
        approved = LDialog_PickList("Confirmation 2/3: Review affected cells - choose CONTINUE",
                                    items, scan->cellCount + 2, 0) == 1;
    }
    else
        LDialog_AlertBox("Not enough memory for the affected cell preview.");

    free(items);
    free(rows);
    return approved;
}

void ClearAllShapeProperties(void)
{
    LCell current = LCell_GetVisible();
    LFile file;
    ClearPropScan scan = {0};
    char sizeText[32];
    char prompt[640];
    char confirmInput[256] = "";
    int i;
    int modifiedCells = 0;
    unsigned long cleanedShapes = 0, deletedProps = 0, failedProps = 0;
    int allocErrors = 0;
    uint64_t freedBytes = 0;

    if (!current)
        return;
    file = LCell_GetFile(current);

    if (!ClearPropScanDesign(file, &scan))
    {
        LDialog_AlertBox("Not enough memory to scan shape properties.");
        return;
    }

    if (scan.totalProperties == 0)
    {
        char msg[320];
        if (scan.skippedLockedCells > 0 || scan.lockedLayerProperties > 0)
            snprintf(msg, sizeof(msg),
                     "No writable shape properties found across %d scanned cell(s).\n"
                     "Skipped: %d locked cell(s), %lu property(ies) on locked/protected layers.",
                     scan.scannedCells, scan.skippedLockedCells, scan.lockedLayerProperties);
        else
            snprintf(msg, sizeof(msg),
                     "No shape properties found across %d scanned cell(s).",
                     scan.scannedCells);
        LDialog_AlertBox(msg);
        free(scan.cells);
        return;
    }

    ClearPropFormatBytes(scan.totalBytes, sizeText, sizeof(sizeText));

    /* Confirmation 1/3: High-level summary and irreversibility warning. */
    snprintf(prompt, sizeof(prompt),
             "Confirmation 1/3: Clear ALL shape properties across the design?\n\n"
             "Cells with shape properties: %d / %d scanned\n"
             "Shapes with properties: %lu\n"
             "Properties to delete: %lu (%s)\n"
             "Skipped: %d locked cell(s), %lu locked-layer property(ies)\n\n"
             "WARNING:\n"
             "- Removes ALL properties on shapes (including saved fillet contours and macro undo tags).\n"
             "- CANNOT be undone with Undo_Last_Macro.\n"
             "- Save a backup copy before continuing!\n\n"
             "Continue to Confirmation 2/3?",
             scan.cellCount, scan.scannedCells, scan.totalShapes,
             scan.totalProperties, sizeText,
             scan.skippedLockedCells, scan.lockedLayerProperties);
    if (!LDialog_YesNoBox(prompt))
    {
        free(scan.cells);
        return;
    }

    /* Confirmation 2/3: Per-cell preview PickList defaulted to Cancel. */
    if (!ClearPropConfirmPickList(&scan))
    {
        free(scan.cells);
        return;
    }

    /* Confirmation 3/3: Explicit typed keyword with empty default. */
    snprintf(prompt, sizeof(prompt),
             "Type CLEAR to permanently delete %lu properties (%s) in %d cell(s):",
             scan.totalProperties, sizeText, scan.cellCount);
    if (!LDialog_InputBox("Confirmation 3/3: FINAL WARNING", prompt, confirmInput) ||
        !ClearPropConfirmKeyword(confirmInput, "CLEAR"))
    {
        LDialog_AlertBox("Cancelled. No shape properties were modified.");
        free(scan.cells);
        return;
    }

    for (i = 0; i < scan.cellCount; i++)
    {
        LCell cell = scan.cells[i].cell;
        LLayer layer;
        unsigned long cellDeleted = 0;
        for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
        {
            LObject obj;
            if (!OutputLayerIsWritable(layer))
                continue;
            for (obj = LObject_GetList(cell, layer); obj != NULL; obj = LObject_GetNext(obj))
            {
                unsigned long beforeDeleted = deletedProps;
                if (!ClearPropIsShapeObject(obj))
                    continue;
                if (!ClearPropDeleteEntityProperties((LEntity)obj, &deletedProps, &failedProps, &freedBytes))
                    allocErrors++;
                if (deletedProps > beforeDeleted)
                {
                    cleanedShapes++;
                    cellDeleted += deletedProps - beforeDeleted;
                }
            }
        }
        if (cellDeleted > 0)
        {
            LCell_SetChanged(cell);
            modifiedCells++;
        }
    }

    free(scan.cells);
    LDisplay_Refresh();

    ClearPropFormatBytes(freedBytes, sizeText, sizeof(sizeText));
    snprintf(prompt, sizeof(prompt),
             "Shape properties cleared.\n\n"
             "Modified cells: %d\n"
             "Cleaned shapes: %lu\n"
             "Deleted properties: %lu (%s)\n"
             "Failed deletions: %lu%s\n"
             "Skipped: %d locked cell(s), %lu locked-layer property(ies)\n\n"
             "Save the design file to reclaim disk space.",
             modifiedCells, cleanedShapes, deletedProps, sizeText,
             failedProps, allocErrors ? " (memory allocation error occurred)" : "",
             scan.skippedLockedCells, scan.lockedLayerProperties);
    LDialog_AlertBox(prompt);
}
#endif
