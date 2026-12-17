#ifndef LEDIT_SCALE_H
#define LEDIT_SCALE_H

/* Express a positive scale as a reduced UPI magnification. */
static int LayoutScaleRatio(double factor, LMagnification *ratio)
{
    if (!(factor > 0) || !isfinite(factor) || factor > WORLD_MAX)
        return 0;
    unsigned long d = (unsigned long)fmin(100000000, floor(WORLD_MAX / factor));
    unsigned long n = (unsigned long)round(factor*d);
    if (!n || fabs((double)n/d-factor) > 1e-7*factor)
        return 0;
    unsigned long a = n, b = d;
    while (b)
    {
        unsigned long t = a%b;
        a = b;
        b = t;
    }
    ratio->num = n/a;
    ratio->denom = d/a;
    return 1;
}

static int ScaleLayoutItem(LCell cell, LObject obj, OutputLayerChoice *choice,
                           int useCenter, LPoint pivot, double factor)
{
    LShapeType type = LObject_GetShape(obj);
    LInstance inst = type == LObjInstance ? LObject_GetInstance(obj) : NULL;
    if (!inst && (type < LBox || type > LPie))
        return 0;
    LRect box = inst ? LInstance_GetMbb(inst) : LObject_GetMbb(obj);
    if (useCenter)
        pivot = LPoint_Set((box.x0+box.x1)/2, (box.y0+box.y1)/2);
    if (pivot.x + (box.x0-pivot.x)*factor < -WORLD_MAX ||
        pivot.x + (box.x1-pivot.x)*factor > WORLD_MAX ||
        pivot.y + (box.y0-pivot.y)*factor < -WORLD_MAX ||
        pivot.y + (box.y1-pivot.y)*factor > WORLD_MAX)
        return 0;
    if (inst)
    {
        if (!LInstance_GetCell(inst) || LInstance_GetLock(inst))
            return 0;
        LTransform_Ex99 t = LInstance_GetTransform_Ex99(inst);
        LPoint delta = LInstance_GetDelta(inst);
        double x = pivot.x + (t.translation.x-pivot.x)*factor;
        double y = pivot.y + (t.translation.y-pivot.y)*factor;
        if (!t.magnification.denom || fabs(x) > WORLD_MAX || fabs(y) > WORLD_MAX ||
            fabs(delta.x*factor) > WORLD_MAX || fabs(delta.y*factor) > WORLD_MAX ||
            !LayoutScaleRatio(factor*t.magnification.num/t.magnification.denom, &t.magnification))
            return 0;
        t.translation = LPoint_Set((long)round(x), (long)round(y));
        delta = LPoint_Set((long)round(delta.x*factor), (long)round(delta.y*factor));
        return CreateTrackedInstance(cell, inst, t, delta);
    }
    LLayer layer = ResolveObjectOutputLayer(cell, choice, obj);
    if (!layer)
        return 1; /* Reported by ReportSkippedOutputLayers. */
    LMagnification mag;
    if (!LayoutScaleRatio(factor, &mag))
        return 0;
    double dx = (1-factor)*pivot.x, dy = (1-factor)*pivot.y;
    if (fabs(dx) > WORLD_MAX || fabs(dy) > WORLD_MAX)
        return 0;
    LTransform_Ex99 tr = LTransform_Set_Ex99((long)round(dx), (long)round(dy), LRotate0, mag);
    LObject copy = LObject_Copy(cell, layer, obj);
    if (!copy || copy == obj)
        return 0;
    LObject_Transform_Ex99(copy, tr);
    return 1;
}

static void ScaleLayoutSelection(int useCenter)
{
    LCell cell = LCell_GetVisible();
    LSelection item;
    int count = 0, shapes = 0, i = 0, failed = 0;
    for (item = LSelection_GetList(); item; item = LSelection_GetNext(item))
    {
        LObject obj = LSelection_GetObject(item);
        if (!obj)
            continue;
        count++;
        shapes += LObject_GetShape(obj) != LObjInstance;
    }
    if (!cell || !count)
    {
        LDialog_AlertBox("Select shapes or cell instances.");
        return;
    }
    LDialogItem params[] = {{"Scale factor (>0)", "1"}, {"Center X (um)", "0"}, {"Center Y (um)", "0"}};
    if (!LDialog_MultiLineInputBox(useCenter ? "Scale about individual centers" : "Scale about point",
                                    params, useCenter ? 1 : 3))
        return;
    double factor, x = 0, y = 0;
    LFile file = LCell_GetFile(cell);
    double bound = LFile_IntUtoMicrons(file, WORLD_MAX);
    if (!ReadMacroNumber(params[0].value, &factor) || factor <= 0 ||
        (!useCenter && (!ReadMacroNumber(params[1].value, &x) || !ReadMacroNumber(params[2].value, &y) ||
                        fabs(x) > bound || fabs(y) > bound)))
    {
        LDialog_AlertBox("Invalid scale or center.");
        return;
    }
    OutputLayerChoice output = {0};
    if (shapes && !ChooseLayerWithDefault(cell, 1, 1, &output))
        return;
    LPoint pivot = LPoint_Set(LFile_MicronsToIntU(file,x), LFile_MicronsToIntU(file,y));
    LObject *objects = malloc((size_t)count * sizeof(*objects));
    if (!objects)
        return;
    for (item = LSelection_GetList(); item && i < count; item = LSelection_GetNext(item))
    {
        LObject obj = LSelection_GetObject(item);
        if (obj)
            objects[i++] = obj;
    }
    count = i;
    for (i = 0; i < count; i++)
        if (!ScaleLayoutItem(cell, objects[i], &output, useCenter, pivot, factor))
            failed++;
    free(objects);
    ReportSkippedOutputLayers(&output);
    if (failed)
    {
        char msg[120];
        snprintf(msg, sizeof(msg), "Skipped %d locked, unsupported or unscalable items.", failed);
        LDialog_AlertBox(msg);
    }
    LDisplay_Refresh();
}

void ScaleSelectionAroundPoint(void) { ScaleLayoutSelection(0); }
void ScaleSelectionAroundObjectCenters(void) { ScaleLayoutSelection(1); }

#endif
