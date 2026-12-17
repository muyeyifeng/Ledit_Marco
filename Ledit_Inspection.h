#ifndef LEDIT_INSPECTION_H
#define LEDIT_INSPECTION_H

typedef struct
{
    LObject object;
    LLayer layer;
    double x, y, metric, degrees, height, halfView;
} LayoutHit;

typedef struct { LayoutHit *hits; int count, capacity; } LayoutResults;

static int ReadMacroNumber(const char *value, double *number)
{
    char *end;
    *number = strtod(value, &end);
    if (end == value)
        return 0;
    while (*end == ' ' || *end == '\t')
        end++;
    return !*end && isfinite(*number);
}

static int AddLayoutHit(LayoutResults *results, LayoutHit hit)
{
    if (results->count == results->capacity)
    {
        if (results->capacity > INT_MAX / 2)
            return 0;
        int size = results->capacity ? 2 * results->capacity : 64;
        LayoutHit *hits = realloc(results->hits, (size_t)size * sizeof(*hits));
        if (!hits)
            return 0;
        results->hits = hits;
        results->capacity = size;
    }
    results->hits[results->count++] = hit;
    return 1;
}

static int CompareLayoutHits(const void *first, const void *second)
{
    const LayoutHit *a = first, *b = second;
    return (a->metric > b->metric) - (a->metric < b->metric);
}

/* A tiny jog can have either a short incident edge or a small excursion
   from the chord joining its neighbours. Include both signs of turn. */
static int MeasureKink(DPoint a, DPoint b, DPoint c, double limit, double minAngle, LayoutHit *hit)
{
    DPoint u = OutlineSubtract(b, a), v = OutlineSubtract(c, b);
    DPoint chord = OutlineSubtract(c, a);
    double length = fmin(hypot(u.x,u.y), hypot(v.x,v.y));
    if (length == 0)
        return 0;
    double turn = atan2(OutlineCross(u,v), OutlineDot(u,v)) * 180 / M_PI;
    if (fabs(turn) < minAngle || fabs(turn) < 1e-8)
        return 0;
    double d2 = OutlineDot(chord,chord);
    double t = d2 ? fmax(0, fmin(1, OutlineDot(u,chord) / d2)) : 0;
    double height = hypot(u.x - t*chord.x, u.y - t*chord.y);
    if (length > limit && (height > limit || fabs(turn) > 30))
        return 0;
    hit->x = b.x;
    hit->y = b.y;
    hit->metric = length;
    hit->degrees = turn;
    hit->height = height;
    hit->halfView = 4 * fmin(limit, length);
    return 1;
}

static int FindPolygonKinks(LayoutResults *results, LayoutHit hit, double limit, double angle)
{
    int n = LVertex_GetCount(hit.object);
    if (n < 3)
        return 1;
    LVertex *vertices = malloc((size_t)n * sizeof(*vertices));
    if (!vertices)
        return 0;
    int i = 0;
    LVertex vertex;
    for (vertex = LObject_GetVertexList(hit.object); vertex && i < n; vertex = LVertex_GetNext(vertex))
        vertices[i++] = vertex;
    n = i;
    int ok = 1;
    for (i = 0; n >= 3 && i < n && ok; i++)
    {
        int prev = (i+n-1)%n;
        if (LVertex_HasCurve(vertices[prev]) || LVertex_HasCurve(vertices[i]))
            continue;
        LPoint a = LVertex_GetPoint(vertices[prev]), b = LVertex_GetPoint(vertices[i]);
        LPoint c = LVertex_GetPoint(vertices[(i+1)%n]);
        if (MeasureKink(OutlinePoint(a.x,a.y), OutlinePoint(b.x,b.y), OutlinePoint(c.x,c.y),
                        limit, angle, &hit))
            ok = AddLayoutHit(results, hit);
    }
    free(vertices);
    return ok;
}

static void FocusLayoutHit(LCell cell, LayoutHit hit, double unit)
{
    double r = fmax(0.05 / unit, hit.halfView);
    LRect view = LRect_Set((long)fmax(-WORLD_MAX, floor(hit.x-r)), (long)fmax(-WORLD_MAX, floor(hit.y-r)),
                           (long)fmin(WORLD_MAX, ceil(hit.x+r)), (long)fmin(WORLD_MAX, ceil(hit.y+r)));
    LSelection_DeselectAll();
    LStatus selected = LSelection_AddObject(hit.object);
    LStatus zoom = LCell_SetView(cell, view);
    LDisplay_Refresh();
    if (zoom != LStatusOK || selected != LStatusOK)
        LStatusBar_SetMsg("Could not zoom or select. Check layer visibility and selection filters.");
}

static void InspectLayout(int corners)
{
    LCell cell = LCell_GetVisible();
    if (!cell)
        return;
    LFile file = LCell_GetFile(cell);
    double unit = LFile_IntUtoMicrons(file, 1), limit = 0, angle = 0;
    LDialogItem settings[] = {{"Max edge or shallow deviation (um)", "0.05"},
                              {"Min absolute turn (deg)", "5"}};
    LDialogItem area[] = {{"Max area (um^2, 0 = all)", "0"}};
    if (corners ? !LDialog_MultiLineInputBox("Small polygon corners", settings, 2) :
                  !LDialog_MultiLineInputBox("Find smallest shapes", area, 1))
        return;
    if (!(unit > 0) || !ReadMacroNumber(corners ? settings[0].value : area[0].value, &limit) ||
        limit < 0 || (corners && (!limit || !ReadMacroNumber(settings[1].value, &angle) ||
                                 angle < 0 || angle > 180)))
    {
        LDialog_AlertBox("Invalid threshold or design units.");
        return;
    }
    LayoutResults results = {0};
    LLayer layer;
    int ok = 1;
    for (layer = LLayer_GetList(file); layer && ok; layer = LLayer_GetNext(layer))
    {
        if (LLayer_IsDerived(layer))
            continue;
        LObject obj;
        for (obj = LObject_GetList(cell, layer); obj && ok; obj = LObject_GetNext(obj))
        {
            LShapeType type = LObject_GetShape(obj);
            LayoutHit hit = {0};
            hit.object = obj;
            hit.layer = layer;
            if (corners)
            {
                if (type == LPolygon)
                    ok = FindPolygonKinks(&results, hit, limit/unit, angle);
                continue;
            }
            if (type < LBox || type > LPie)
                continue;
            hit.metric = fabs(LObject_Area(obj)) * unit * unit;
            if (!isfinite(hit.metric) || (limit > 0 && hit.metric > limit))
                continue;
            LRect box = LObject_GetMbb(obj);
            hit.x = (box.x0 + (double)box.x1) / 2;
            hit.y = (box.y0 + (double)box.y1) / 2;
            hit.halfView = 2 * fmax(box.x1-box.x0, box.y1-box.y0);
            ok = AddLayoutHit(&results, hit);
        }
    }
    if (!ok || !results.count)
    {
        LDialog_AlertBox(ok ? "No matches in this cell." : "Not enough memory to scan this cell.");
        free(results.hits);
        return;
    }
    qsort(results.hits, results.count, sizeof(*results.hits), CompareLayoutHits);
    int selected = 0;
    for (;;)
    {
        FocusLayoutHit(cell, results.hits[selected], unit);
        const char *items[52];
        char rows[50][240], title[120];
        int page = (selected/50)*50, i, n = results.count-page;
        if (n > 50)
            n = 50;
        for (i = 0; i < n; i++)
        {
            LayoutHit h = results.hits[page+i];
            char detail[105], name[64] = "";
            LLayer_GetName(h.layer, name, sizeof(name));
            name[sizeof(name)-1] = 0;
            if (corners)
                snprintf(detail, sizeof(detail), "edge %.6g um, deviation %.6g um, turn %+.3g deg",
                         h.metric*unit, h.height*unit, h.degrees);
            else
                snprintf(detail, sizeof(detail), "%.8g um^2", h.metric);
            snprintf(rows[i], sizeof(rows[i]), "%d. %s  [%d/%d] %s  (%.8g, %.8g) um", page+i+1,
                     name, LLayer_GetLayerNumber(h.layer), LLayer_GetPurposeNumber(h.layer),
                     detail, h.x*unit, h.y*unit);
            items[i] = rows[i];
        }
        int count = n;
        if (page+n < results.count)
            items[count++] = "Next page";
        if (page)
            items[count++] = "Previous page";
        snprintf(title, sizeof(title), "%d matches - OK to locate, Cancel to finish", results.count);
        int pick = LDialog_PickList(title, items, count, selected-page);
        if (pick < 0 || pick >= count || pick+page == selected)
            break;
        if (pick < n)
            selected = page + pick;
        else
            selected = pick == n && page+n < results.count ? page+n : page-50;
    }
    free(results.hits);
}

void FindSmallShapes(void) { InspectLayout(0); }
void FindSmallCorners(void) { InspectLayout(1); }
#endif
