#ifndef LEDIT_BATCH_CELL_BIAS_H
#define LEDIT_BATCH_CELL_BIAS_H

#define BATCH_BIAS_MAX_CELLS 500
#define BATCH_BIAS_EPS 1e-9

typedef enum
{
    BatchStatusCreate = 0,
    BatchStatusSkipSource,
    BatchStatusSkipExists
} BatchCellStatus;

typedef struct
{
    double biasUm;
    LCoord biasDbu;
    double nameVal;
    char name[MAX_CELL_NAME];
    BatchCellStatus status;
} BatchBiasItem;

typedef struct
{
    BatchBiasItem *items;
    int count;
    int createCount;
    int skipSourceCount;
    int skipExistsCount;
} BatchBiasPlan;

static int BatchMaxInt(int a, int b)
{
    return a > b ? a : b;
}

static int BatchIsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int BatchIsBlank(const char *text)
{
    if (!text)
        return 1;
    while (*text)
    {
        if (!BatchIsSpace(*text))
            return 0;
        text++;
    }
    return 1;
}

static void BatchTrim(const char *src, char *dst, size_t dstSize)
{
    if (!dst || dstSize == 0)
        return;
    dst[0] = '\0';
    if (!src)
        return;
    while (*src && BatchIsSpace(*src))
        src++;
    size_t len = strlen(src);
    while (len > 0 && BatchIsSpace(src[len - 1]))
        len--;
    if (len >= dstSize)
        len = dstSize - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static int BatchParseDouble(const char *text, double *out)
{
    char trimmed[64];
    char *end = NULL;
    double val;
    BatchTrim(text, trimmed, sizeof(trimmed));
    if (!trimmed[0])
        return 0;
    val = strtod(trimmed, &end);
    if (end == trimmed || *end != '\0' || !isfinite(val))
        return 0;
    *out = val;
    return 1;
}

static int BatchCountDecimalsValue(double val)
{
    char buf[64];
    char *dot;
    int len;
    snprintf(buf, sizeof(buf), "%.6f", fabs(val));
    dot = strchr(buf, '.');
    if (!dot)
        return 0;
    len = (int)strlen(dot + 1);
    while (len > 0 && dot[len] == '0')
        len--;
    return len;
}

static int BatchCountDecimalsString(const char *text, double fallbackVal)
{
    char trimmed[64];
    const char *p;
    int count = 0;
    BatchTrim(text, trimmed, sizeof(trimmed));
    if (!trimmed[0])
        return BatchCountDecimalsValue(fallbackVal);
    if (strchr(trimmed, 'e') || strchr(trimmed, 'E'))
        return BatchCountDecimalsValue(fallbackVal);
    p = strchr(trimmed, '.');
    if (!p)
        return 0;
    p++;
    while (*p >= '0' && *p <= '9')
    {
        count++;
        p++;
    }
    return count > 6 ? 6 : count;
}

static int BatchBuildSequence(double start, double end, double step,
                              double *outValues, int maxCount, int *outCount,
                              char *err, size_t errSize)
{
    double span = fabs(end - start);
    double absStep = fabs(step);
    if (span <= BATCH_BIAS_EPS)
    {
        outValues[0] = fabs(start) < 1e-12 ? 0.0 : start;
        *outCount = 1;
        return 1;
    }
    if (absStep <= 1e-12)
    {
        snprintf(err, errSize, "Step must be nonzero when start and end differ.");
        return 0;
    }
    double ratio = span / absStep;
    if (!isfinite(ratio) || ratio > (double)(maxCount - 1) + 1e-7)
    {
        snprintf(err, errSize, "Range produces more than %d cells. Increase step or narrow range.", maxCount);
        return 0;
    }
    int steps = (int)floor(ratio + 1e-9);
    int count = steps + 1;
    if (count > maxCount)
    {
        snprintf(err, errSize, "Range produces more than %d cells. Increase step or narrow range.", maxCount);
        return 0;
    }
    double dir = end >= start ? 1.0 : -1.0;
    int exactEnd = fabs(ratio - (double)steps) < 1e-7;
    int i;
    for (i = 0; i < count; i++)
    {
        double v = (i == steps && exactEnd) ? end : (start + dir * (double)i * absStep);
        if (fabs(v) < 1e-12)
            v = 0.0;
        outValues[i] = v;
    }
    *outCount = count;
    return 1;
}

static int BatchIsNumberToken(const char *s)
{
    int digits = 0, dots = 0;
    if (!s || !*s)
        return 0;
    if (*s == '+' || *s == '-')
        s++;
    while (*s)
    {
        if (*s >= '0' && *s <= '9')
            digits++;
        else if (*s == '.')
            dots++;
        else
            return 0;
        s++;
    }
    return digits > 0 && dots <= 1;
}

/* Suggest 0_Flap_Slit_XX from 0_Flap_Slit_0.5, or <source>_XX otherwise. */
static void BatchSuggestTemplate(const char *sourceName, char *outTemplate, size_t outSize)
{
    const char *sep = strrchr(sourceName, '_');
    if (sep && sep > sourceName && BatchIsNumberToken(sep + 1))
    {
        size_t prefixLen = (size_t)(sep - sourceName) + 1;
        snprintf(outTemplate, outSize, "%.*sXX", (int)prefixLen, sourceName);
    }
    else
        snprintf(outTemplate, outSize, "%s_XX", sourceName);
}

static int BatchValidateTemplate(const char *tpl, char *err, size_t errSize)
{
    const unsigned char *p = (const unsigned char *)tpl;
    if (!tpl || !tpl[0])
    {
        snprintf(err, errSize, "Cell name template cannot be empty.");
        return 0;
    }
    while (*p)
    {
        unsigned char c = *p++;
        if (c <= 0x20 || c == '*' || c == ':' || c == '/' || c == '\\' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
        {
            snprintf(err, errSize, "Cell name template contains whitespace or an invalid character.");
            return 0;
        }
    }
    return 1;
}

static const char *BatchFindLastMarker(const char *haystack, const char *needle)
{
    const char *found = NULL;
    const char *cur = haystack;
    while ((cur = strstr(cur, needle)) != NULL)
    {
        found = cur;
        cur++;
    }
    return found;
}

static void BatchFormatNumber(double value, int decimals, char *outBuf, size_t outSize)
{
    char raw[64];
    double v = fabs(value) < 1e-12 ? 0.0 : value;
    snprintf(raw, sizeof(raw), "%.*f", decimals, v);
    /* Prevent formatted "-0" or "-0.00" when tiny negative values round to zero. */
    if (raw[0] == '-')
    {
        const char *p = raw + 1;
        int allZero = 1;
        while (*p)
        {
            if (*p != '0' && *p != '.')
            {
                allZero = 0;
                break;
            }
            p++;
        }
        if (allZero)
            memmove(raw, raw + 1, strlen(raw));
    }
    snprintf(outBuf, outSize, "%s", raw);
}

static int BatchFormatCellName(const char *tpl, double value, int decimals,
                               char *outName, size_t outSize)
{
    char numBuf[64];
    const char *marker;
    int len;
    BatchFormatNumber(value, decimals, numBuf, sizeof(numBuf));
    marker = BatchFindLastMarker(tpl, "XX");
    if (!marker)
        marker = BatchFindLastMarker(tpl, "xx");
    if (marker)
    {
        int prefixLen = (int)(marker - tpl);
        len = snprintf(outName, outSize, "%.*s%s%s", prefixLen, tpl, numBuf, marker + 2);
    }
    else
        len = snprintf(outName, outSize, "%s%s", tpl, numBuf);
    return len > 0 && (size_t)len < outSize;
}

static void FreeBatchBiasPlan(BatchBiasPlan *plan)
{
    if (!plan)
        return;
    free(plan->items);
    memset(plan, 0, sizeof(*plan));
}

static int BatchBuildPlan(LFile file, const char *sourceName, const char *nameTemplate,
                          const char *biasStartStr, const char *biasEndStr, const char *biasStepStr,
                          const char *nameStartStr, const char *nameEndStr, const char *nameStepStr,
                          BatchBiasPlan *plan, char *err, size_t errSize)
{
    double biasStart = 0.0, biasEnd = 0.0, biasStep = 0.0;
    double nameStart = 0.0, nameEnd = 0.0, nameStep = 0.0;
    double biasVals[BATCH_BIAS_MAX_CELLS];
    double nameVals[BATCH_BIAS_MAX_CELLS];
    int count = 0, nameCount = 0, nameDecimals = 0;
    int hasNS, hasNE, hasNP, i, j;
    double maxMicrons;

    memset(plan, 0, sizeof(*plan));
    if (!BatchValidateTemplate(nameTemplate, err, errSize))
        return 0;
    if (!BatchParseDouble(biasStartStr, &biasStart) || !BatchParseDouble(biasEndStr, &biasEnd))
    {
        snprintf(err, errSize, "Enter valid numeric values for BIAS start and BIAS end.");
        return 0;
    }
    if (BatchIsBlank(biasStepStr))
    {
        if (fabs(biasEnd - biasStart) > BATCH_BIAS_EPS)
        {
            snprintf(err, errSize, "Enter a nonzero numeric value for BIAS step.");
            return 0;
        }
        biasStep = 0.0;
    }
    else if (!BatchParseDouble(biasStepStr, &biasStep))
    {
        snprintf(err, errSize, "Enter a valid numeric value for BIAS step.");
        return 0;
    }

    if (!BatchBuildSequence(biasStart, biasEnd, biasStep, biasVals, BATCH_BIAS_MAX_CELLS, &count, err, errSize))
        return 0;

    hasNS = !BatchIsBlank(nameStartStr);
    hasNE = !BatchIsBlank(nameEndStr);
    hasNP = !BatchIsBlank(nameStepStr);
    if ((hasNS && !BatchParseDouble(nameStartStr, &nameStart)) ||
        (hasNE && !BatchParseDouble(nameEndStr, &nameEnd)) ||
        (hasNP && !BatchParseDouble(nameStepStr, &nameStep)))
    {
        snprintf(err, errSize, "Enter valid numeric values for Name XX range (or leave blank for default).");
        return 0;
    }

    if (!hasNS && !hasNE && !hasNP)
    {
        for (i = 0; i < count; i++)
            nameVals[i] = biasVals[i];
        nameDecimals = BatchMaxInt(BatchCountDecimalsString(biasStartStr, biasStart),
                                   BatchMaxInt(BatchCountDecimalsString(biasEndStr, biasEnd),
                                               BatchCountDecimalsString(biasStepStr, biasStep)));
    }
    else if (hasNE && hasNP)
    {
        double ns = hasNS ? nameStart : biasStart;
        if (!BatchBuildSequence(ns, nameEnd, nameStep, nameVals, BATCH_BIAS_MAX_CELLS, &nameCount, err, errSize))
            return 0;
        if (nameCount != count)
        {
            snprintf(err, errSize, "BIAS count (%d) does not match Name XX count (%d). Check ranges and steps.",
                     count, nameCount);
            return 0;
        }
        nameDecimals = BatchMaxInt(hasNS ? BatchCountDecimalsString(nameStartStr, nameStart)
                                         : BatchCountDecimalsString(biasStartStr, biasStart),
                                   BatchMaxInt(BatchCountDecimalsString(nameEndStr, nameEnd),
                                               BatchCountDecimalsString(nameStepStr, nameStep)));
    }
    else if (hasNE && !hasNP)
    {
        double ns = hasNS ? nameStart : biasStart;
        int startDec = hasNS ? BatchCountDecimalsString(nameStartStr, nameStart)
                             : BatchCountDecimalsString(biasStartStr, biasStart);
        int endDec = BatchCountDecimalsString(nameEndStr, nameEnd);
        if (count == 1)
        {
            if (fabs(nameEnd - ns) > BATCH_BIAS_EPS)
            {
                snprintf(err, errSize, "Single BIAS value cannot span different Name XX start and end.");
                return 0;
            }
            nameVals[0] = fabs(ns) < 1e-12 ? 0.0 : ns;
            nameDecimals = BatchMaxInt(startDec, endDec);
        }
        else
        {
            double stepN = (nameEnd - ns) / (double)(count - 1);
            for (i = 0; i < count; i++)
            {
                double v = (i == count - 1) ? nameEnd : (ns + (double)i * stepN);
                nameVals[i] = fabs(v) < 1e-12 ? 0.0 : v;
            }
            nameDecimals = BatchMaxInt(BatchMaxInt(startDec, endDec), BatchCountDecimalsValue(stepN));
        }
    }
    else if (!hasNE && hasNP)
    {
        double ns = hasNS ? nameStart : biasStart;
        int startDec = hasNS ? BatchCountDecimalsString(nameStartStr, nameStart)
                             : BatchCountDecimalsString(biasStartStr, biasStart);
        if (count > 1 && fabs(nameStep) <= 1e-12)
        {
            snprintf(err, errSize, "Name XX step must be nonzero when generating multiple cells.");
            return 0;
        }
        for (i = 0; i < count; i++)
        {
            double v = ns + (double)i * nameStep;
            nameVals[i] = fabs(v) < 1e-12 ? 0.0 : v;
        }
        nameDecimals = BatchMaxInt(startDec, BatchCountDecimalsString(nameStepStr, nameStep));
    }
    else
    {
        /* Only Name XX start provided: step matches BIAS direction and step magnitude. */
        double dir = biasEnd >= biasStart ? 1.0 : -1.0;
        double stepN = dir * fabs(biasStep);
        for (i = 0; i < count; i++)
        {
            double v = nameStart + (double)i * stepN;
            nameVals[i] = fabs(v) < 1e-12 ? 0.0 : v;
        }
        nameDecimals = BatchMaxInt(BatchCountDecimalsString(nameStartStr, nameStart),
                                   BatchCountDecimalsString(biasStepStr, biasStep));
    }
    if (nameDecimals < 0)
        nameDecimals = 0;
    if (nameDecimals > 6)
        nameDecimals = 6;

    maxMicrons = LFile_IntUtoMicrons(file, WORLD_MAX / 2);
    plan->items = calloc((size_t)count, sizeof(*plan->items));
    if (!plan->items)
    {
        snprintf(err, errSize, "Not enough memory for the batch cell plan.");
        return 0;
    }
    plan->count = count;

    for (i = 0; i < count; i++)
    {
        BatchBiasItem *item = &plan->items[i];
        LCoord absDbu;
        if (fabs(biasVals[i]) > maxMicrons)
        {
            snprintf(err, errSize, "BIAS value %.6g um exceeds the layout coordinate range.", biasVals[i]);
            FreeBatchBiasPlan(plan);
            return 0;
        }
        item->biasUm = biasVals[i];
        absDbu = LFile_MicronsToIntU(file, fabs(biasVals[i]));
        item->biasDbu = biasVals[i] < 0.0 ? -absDbu : absDbu;
        item->nameVal = nameVals[i];
        if (!BatchFormatCellName(nameTemplate, nameVals[i], nameDecimals, item->name, sizeof(item->name)))
        {
            snprintf(err, errSize, "Generated cell name exceeds maximum length.");
            FreeBatchBiasPlan(plan);
            return 0;
        }
        for (j = 0; j < i; j++)
        {
            if (strcmp(plan->items[j].name, item->name) == 0)
            {
                snprintf(err, errSize, "Duplicate target cell name '%s'. Check template or step.", item->name);
                FreeBatchBiasPlan(plan);
                return 0;
            }
        }
        if (strcmp(item->name, sourceName) == 0)
        {
            item->status = BatchStatusSkipSource;
            plan->skipSourceCount++;
        }
        else if (LCell_Find(file, item->name) != NULL)
        {
            item->status = BatchStatusSkipExists;
            plan->skipExistsCount++;
        }
        else
        {
            item->status = BatchStatusCreate;
            plan->createCount++;
        }
    }
    return 1;
}

static LCell BatchPickSourceCell(LFile file, LCell current)
{
    LCell cell, chosen = NULL;
    int capacity = 0, count = 0, defaultIdx = 0;
    for (cell = LCell_GetList(file); cell != NULL; cell = LCell_GetNext(cell))
        capacity++;
    if (capacity == 0)
        return NULL;

    LCell *cells = calloc((size_t)capacity, sizeof(*cells));
    char (*labels)[MAX_CELL_NAME] = calloc((size_t)capacity, sizeof(*labels));
    const char **items = calloc((size_t)capacity, sizeof(*items));
    if (cells && labels && items)
    {
        for (cell = LCell_GetList(file); cell != NULL; cell = LCell_GetNext(cell))
        {
            MacroUndoTag backup;
            LCellCacheStatus st;
            if (ReadMacroUndoTag((LEntity)cell, MACRO_UNDO_BACKUP, &backup) && backup.id == 0)
                continue;
            st = LCell_GetCacheStatus(cell);
            if (st == LCellUnresolved || st == LCellDeleted || st == LCellCycleBreaker)
                continue;
            LCell_GetFullName(cell, labels[count], MAX_CELL_NAME);
            labels[count][MAX_CELL_NAME - 1] = '\0';
            if (!labels[count][0])
                continue;
            cells[count] = cell;
            items[count] = labels[count];
            if (cell == current)
                defaultIdx = count;
            count++;
        }
        if (count > 0)
        {
            int picked = LDialog_PickList("Batch cell bias - select source cell", items, count, defaultIdx);
            if (picked >= 0 && picked < count)
                chosen = cells[picked];
        }
    }
    else
        LDialog_AlertBox("Not enough memory for the cell list.");

    free(items);
    free(labels);
    free(cells);
    return chosen;
}

static int BatchPickTargetLayers(LFile file, LCell sourceCell, LLayer **outLayers, int *outCount)
{
    LLayer layer;
    int capacity = 0, count = 0, totalShapes = 0;
    *outLayers = NULL;
    *outCount = 0;

    for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
        capacity++;
    if (capacity == 0)
    {
        LDialog_AlertBox("No layers found in the current design.");
        return 0;
    }

    LLayer *layers = calloc((size_t)capacity, sizeof(*layers));
    int *shapeCounts = calloc((size_t)capacity, sizeof(*shapeCounts));
    char (*labels)[256] = calloc((size_t)(capacity + 1), sizeof(*labels));
    const char **options = calloc((size_t)(capacity + 1), sizeof(*options));
    int ok = 0;

    if (layers && shapeCounts && labels && options)
    {
        for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
        {
            LObject obj;
            int shapes = 0;
            if (!OutputLayerIsWritable(layer))
                continue;
            for (obj = LObject_GetList(sourceCell, layer); obj != NULL; obj = LObject_GetNext(obj))
            {
                LShapeType shape = LObject_GetShape(obj);
                if (shape >= LBox && shape <= LPie)
                    shapes++;
            }
            if (shapes == 0)
                continue;
            layers[count] = layer;
            shapeCounts[count] = shapes;
            totalShapes += shapes;
            count++;
        }

        if (count == 0)
            LDialog_AlertBox("Source cell has no shapes on writable layers to grow or shrink.");
        else if (count == 1)
        {
            *outLayers = malloc(sizeof(**outLayers));
            if (*outLayers)
            {
                (*outLayers)[0] = layers[0];
                *outCount = 1;
                ok = 1;
            }
            else
                LDialog_AlertBox("Not enough memory for target layer list.");
        }
        else
        {
            int i;
            snprintf(labels[0], sizeof(labels[0]), "All writable layers (%d layers, %d shapes)",
                     count, totalShapes);
            options[0] = labels[0];
            for (i = 0; i < count; i++)
            {
                char name[160] = "";
                const unsigned char *c;
                const char *safeName;
                LLayer_GetName(layers[i], name, sizeof(name));
                name[sizeof(name) - 1] = '\0';
                c = (const unsigned char *)name;
                while (*c >= 0x20 && *c <= 0x7e)
                    c++;
                safeName = (*c == '\0' && name[0] != '\0') ? name : "Layer";
                snprintf(labels[i + 1], sizeof(labels[i + 1]), "%s  [%d/%d] (%d shapes)",
                         safeName, LLayer_GetLayerNumber(layers[i]),
                         LLayer_GetPurposeNumber(layers[i]), shapeCounts[i]);
                options[i + 1] = labels[i + 1];
            }
            int picked = LDialog_PickList("Layers to grow/shrink", options, count + 1, 0);
            if (picked == 0)
            {
                *outLayers = malloc((size_t)count * sizeof(**outLayers));
                if (*outLayers)
                {
                    memcpy(*outLayers, layers, (size_t)count * sizeof(**outLayers));
                    *outCount = count;
                    ok = 1;
                }
                else
                    LDialog_AlertBox("Not enough memory for target layer list.");
            }
            else if (picked > 0 && picked <= count)
            {
                *outLayers = malloc(sizeof(**outLayers));
                if (*outLayers)
                {
                    (*outLayers)[0] = layers[picked - 1];
                    *outCount = 1;
                    ok = 1;
                }
                else
                    LDialog_AlertBox("Not enough memory for target layer list.");
            }
        }
    }
    else
        LDialog_AlertBox("Not enough memory for the layer list.");

    free(options);
    free(labels);
    free(shapeCounts);
    free(layers);
    return ok;
}

static int BatchApplyBiasToLayer(LCell dest, LLayer layer, LCoord biasDbu, int *vanishedLayers)
{
    int count = 0, capacity = 0, i;
    LObject obj;
    LObject *inputs = NULL;
    for (obj = LObject_GetList(dest, layer); obj != NULL; obj = LObject_GetNext(obj))
    {
        LShapeType shape = LObject_GetShape(obj);
        if (shape < LBox || shape > LPie)
            continue;
        if (count == capacity)
        {
            int newCap = capacity ? capacity * 2 : 32;
            LObject *next = realloc(inputs, (size_t)newCap * sizeof(*inputs));
            if (!next)
            {
                free(inputs);
                return 0;
            }
            inputs = next;
            capacity = newCap;
        }
        inputs[count++] = obj;
    }
    if (count == 0)
    {
        free(inputs);
        return 1;
    }

    LBooleanOperation op = biasDbu > 0 ? LBoolOp_GROW : LBoolOp_SHRINK;
    LCoord amount = biasDbu > 0 ? biasDbu : -biasDbu;
    if (LCell_BooleanOperation(dest, op, amount, inputs, (unsigned int)count,
                               NULL, 0, layer, LFALSE) != LStatusOK)
    {
        free(inputs);
        return 0;
    }
    for (i = 0; i < count; i++)
    {
        if (LObject_Delete(dest, inputs[i]) != LStatusOK)
        {
            free(inputs);
            return 0;
        }
    }
    free(inputs);

    if (biasDbu < 0 && vanishedLayers != NULL)
    {
        int remaining = 0;
        for (obj = LObject_GetList(dest, layer); obj != NULL; obj = LObject_GetNext(obj))
        {
            LShapeType shape = LObject_GetShape(obj);
            if (shape >= LBox && shape <= LPie)
            {
                remaining = 1;
                break;
            }
        }
        if (!remaining)
            (*vanishedLayers)++;
    }
    return 1;
}

static int BatchCreateBiasedCell(LFile destFile, LCell sourceCell,
                                 const LLayer *targetLayers, int targetLayerCount,
                                 const BatchBiasItem *item, int *vanishedLayers)
{
    LFile srcFile = LCell_GetFile(sourceCell);
    LCell dest;
    LLayer layer;
    int i;

    if (LCell_Copy(srcFile, sourceCell, destFile, item->name) != LStatusOK)
        return 0;
    dest = LCell_Find(destFile, item->name);
    if (!dest || dest == sourceCell)
        return 0;
    if (LCell_GetLock(dest))
        LCell_SetLock(dest, 0);

    if (LEntity_PropertyExists((LEntity)dest, DEPTH_NAME_PROPERTY) != LPropertyNotFound)
        LEntity_DeleteProperty((LEntity)dest, DEPTH_NAME_PROPERTY);
    if (LEntity_PropertyExists((LEntity)dest, MACRO_UNDO_JOURNAL) != LPropertyNotFound)
        LEntity_DeleteProperty((LEntity)dest, MACRO_UNDO_JOURNAL);
    for (layer = LLayer_GetList(destFile); layer != NULL; layer = LLayer_GetNext(layer))
    {
        LObject obj;
        if (!OutputLayerIsWritable(layer))
            continue;
        for (obj = LObject_GetList(dest, layer); obj != NULL; obj = LObject_GetNext(obj))
        {
            if (LEntity_PropertyExists((LEntity)obj, MACRO_UNDO_TARGET) != LPropertyNotFound)
                LEntity_DeleteProperty((LEntity)obj, MACRO_UNDO_TARGET);
        }
    }

    if (item->biasDbu != 0)
    {
        for (i = 0; i < targetLayerCount; i++)
        {
            if (!BatchApplyBiasToLayer(dest, targetLayers[i], item->biasDbu, vanishedLayers))
            {
                LCell_Delete(dest);
                return 0;
            }
        }
    }
    LCell_CalcMBB(dest);
    return 1;
}

static int BatchConfirmPlan(const char *sourceName, const BatchBiasPlan *plan)
{
    char (*rows)[MAX_CELL_NAME + 64] = calloc((size_t)plan->count, sizeof(*rows));
    const char **pickItems = calloc((size_t)plan->count + 2, sizeof(*pickItems));
    char applyRow[160];
    char title[MAX_CELL_NAME + 64];
    int approved = 0;

    if (rows && pickItems)
    {
        int i;
        snprintf(applyRow, sizeof(applyRow),
                 "APPLY: create %d cells (%d source skipped, %d existing skipped)",
                 plan->createCount, plan->skipSourceCount, plan->skipExistsCount);
        pickItems[0] = "Cancel - preview only";
        pickItems[1] = applyRow;
        for (i = 0; i < plan->count; i++)
        {
            const BatchBiasItem *item = &plan->items[i];
            const char *tag = item->status == BatchStatusSkipSource ? "[SKIP source]" :
                              item->status == BatchStatusSkipExists ? "[SKIP exists]" : "[CREATE]";
            char opText[48];
            if (item->biasDbu > 0)
                snprintf(opText, sizeof(opText), "grow +%.6g um", item->biasUm);
            else if (item->biasDbu < 0)
                snprintf(opText, sizeof(opText), "shrink -%.6g um", -item->biasUm);
            else
                snprintf(opText, sizeof(opText), "copy (bias 0 um)");
            snprintf(rows[i], sizeof(rows[i]), "%-14s %s   (%s)", tag, item->name, opText);
            pickItems[i + 2] = rows[i];
        }
        snprintf(title, sizeof(title), "Preview from %s - choose APPLY", sourceName);
        approved = LDialog_PickList(title, pickItems, plan->count + 2, 0) == 1;
    }
    else
        LDialog_AlertBox("Not enough memory for the batch preview.");

    free(pickItems);
    free(rows);
    return approved;
}

void BatchCellBias(void)
{
    LCell current = LCell_GetVisible();
    LFile file;
    LCell sourceCell;
    LLayer *targetLayers = NULL;
    int targetLayerCount = 0;
    char sourceName[MAX_CELL_NAME] = "";
    char nameTemplate[512] = "";
    char trimmedTemplate[MAX_CELL_NAME] = "";
    char error[256] = "";
    BatchBiasPlan plan = {0};

    if (!current)
        return;
    file = LCell_GetFile(current);

    sourceCell = BatchPickSourceCell(file, current);
    if (!sourceCell)
        return;
    LCell_GetName(sourceCell, sourceName, sizeof(sourceName));
    sourceName[MAX_CELL_NAME - 1] = '\0';
    if (!sourceName[0])
    {
        LDialog_AlertBox("Could not read the source cell name.");
        return;
    }

    if (!BatchPickTargetLayers(file, sourceCell, &targetLayers, &targetLayerCount))
        return;

    BatchSuggestTemplate(sourceName, nameTemplate, sizeof(nameTemplate));
    if (!LDialog_InputBox("Batch cell bias - cell name template",
                          "Use XX for number (e.g. 0_Flap_Slit_XX):", nameTemplate))
    {
        free(targetLayers);
        return;
    }
    BatchTrim(nameTemplate, trimmedTemplate, sizeof(trimmedTemplate));
    if (!BatchValidateTemplate(trimmedTemplate, error, sizeof(error)))
    {
        LDialog_AlertBox(error);
        free(targetLayers);
        return;
    }

    LDialogItem fields[6] = {
        {"BIAS start (um, +grow/-shrink)", "0"},
        {"BIAS end (um, +grow/-shrink)", "0.75"},
        {"BIAS step (um, abs value)", "0.05"},
        {"Name XX start (blank=BIAS start)", ""},
        {"Name XX end (blank=BIAS end)", ""},
        {"Name XX step (blank=auto)", ""}
    };
    if (!LDialog_MultiLineInputBox("Batch cell bias parameters", fields, 6))
    {
        free(targetLayers);
        return;
    }

    if (!BatchBuildPlan(file, sourceName, trimmedTemplate,
                        fields[0].value, fields[1].value, fields[2].value,
                        fields[3].value, fields[4].value, fields[5].value,
                        &plan, error, sizeof(error)))
    {
        LDialog_AlertBox(error[0] ? error : "Invalid batch parameters.");
        free(targetLayers);
        return;
    }

    if (plan.createCount == 0)
    {
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "No new cells to create (%d matched source cell, %d already exist).",
                 plan.skipSourceCount, plan.skipExistsCount);
        LDialog_AlertBox(msg);
        FreeBatchBiasPlan(&plan);
        free(targetLayers);
        return;
    }

    if (BatchConfirmPlan(sourceName, &plan))
    {
        int i, created = 0, failed = 0, vanishedLayers = 0;
        char summary[320];
        for (i = 0; i < plan.count; i++)
        {
            if (plan.items[i].status != BatchStatusCreate)
                continue;
            if (BatchCreateBiasedCell(file, sourceCell, targetLayers, targetLayerCount,
                                      &plan.items[i], &vanishedLayers))
                created++;
            else
                failed++;
        }
        LDisplay_Refresh();
        if (failed > 0 && vanishedLayers > 0)
            snprintf(summary, sizeof(summary),
                     "Created %d cells from %s. Failed: %d. Skipped: %d source, %d existing. %d shrunk layer(s) became empty.",
                     created, sourceName, failed, plan.skipSourceCount, plan.skipExistsCount, vanishedLayers);
        else if (failed > 0)
            snprintf(summary, sizeof(summary),
                     "Created %d cells from %s. Failed: %d. Skipped: %d source, %d existing.",
                     created, sourceName, failed, plan.skipSourceCount, plan.skipExistsCount);
        else if (vanishedLayers > 0)
            snprintf(summary, sizeof(summary),
                     "Created %d cells from %s. Skipped: %d source, %d existing. Note: %d shrunk layer(s) became empty.",
                     created, sourceName, plan.skipSourceCount, plan.skipExistsCount, vanishedLayers);
        else
            snprintf(summary, sizeof(summary),
                     "Created %d cells from %s. Skipped: %d source, %d existing.",
                     created, sourceName, plan.skipSourceCount, plan.skipExistsCount);
        LDialog_AlertBox(summary);
    }

    FreeBatchBiasPlan(&plan);
    free(targetLayers);
}
#endif
