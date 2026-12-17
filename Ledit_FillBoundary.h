#ifndef LEDIT_FILL_BOUNDARY_H
#define LEDIT_FILL_BOUNDARY_H

/* A read-only cache of master geometry. Instances refer to a master, including
   repeated placements. No temporary L-Edit objects are needed. */
typedef struct { double x0, y0, x1, y1; int valid; } FillBounds;
typedef struct FillMaster FillMaster;
typedef struct FillPlacement FillPlacement;
typedef struct FillContour FillContour;

struct FillContour
{
    LObject object;
    LLayer layer;
    LayoutOutline polygon;
    FillBounds bounds;
    FillContour *next;
};

struct FillPlacement
{
    FillMaster *master;
    FillPlacement *next;
    LPoint origin, repeat, delta;
    double c, s, scale, sign;
    FillBounds single, bounds;
};

struct FillMaster
{
    LCell cell;
    FillContour *contours;
    FillPlacement *children;
    FillMaster *next;
    FillBounds bounds;
    int loading, ready;
};

typedef struct
{
    FillMaster *masters;
    FillPlacement root;
    LLayer *layers;
    int count, capacity;
    LObject direct;
    LFile file;
    const char *error;
} FillBoundary;

static void ReleaseFillBoundary(FillBoundary *mask)
{
    while (mask->masters)
    {
        FillMaster *m = mask->masters;
        mask->masters = m->next;
        while (m->contours)
        {
            FillContour *p = m->contours;
            m->contours = p->next;
            FreeLayoutOutline(&p->polygon);
            free(p);
        }
        while (m->children)
        {
            FillPlacement *child = m->children;
            m->children = child->next;
            free(child);
        }
        free(m);
    }
    free(mask->layers);
}

static void ExtendFillBounds(FillBounds *b, double x, double y)
{
    if (!b->valid)
    {
        b->x0 = b->x1 = x;
        b->y0 = b->y1 = y;
        b->valid = 1;
        return;
    }
    b->x0 = fmin(b->x0,x);
    b->x1 = fmax(b->x1,x);
    b->y0 = fmin(b->y0,y);
    b->y1 = fmax(b->y1,y);
}

static void MergeFillBounds(FillBounds *b, FillBounds add)
{
    if (add.valid)
    {
        ExtendFillBounds(b, add.x0, add.y0);
        ExtendFillBounds(b, add.x1, add.y1);
    }
}

static int RememberFillLayer(FillBoundary *mask, LLayer layer)
{
    int i;
    for (i = 0; i < mask->count; i++)
        if (mask->layers[i] == layer)
            return 1;
    if (mask->count == mask->capacity)
    {
        int capacity = mask->capacity ? mask->capacity*2 : 8;
        LLayer *layers = realloc(mask->layers, (size_t)capacity*sizeof(*layers));
        if (!layers)
            return 0;
        mask->layers = layers;
        mask->capacity = capacity;
    }
    mask->layers[mask->count++] = layer;
    return 1;
}

static int ReadFillPlacement(FillBoundary *mask, LInstance instance, FillPlacement *place)
{
    LCell cell = instance ? LInstance_GetCell(instance) : NULL;
    if (!cell)
    {
        mask->error = "Missing instance master. No circles created.";
        return 0;
    }
    LTransform_Ex99 tr = LInstance_GetTransform_Ex99(instance);
    if (!tr.magnification.num || !tr.magnification.denom || !isfinite(tr.orientation))
    {
        mask->error = "Invalid instance transform. No circles created.";
        return 0;
    }
    place->origin = tr.translation;
    place->scale = (double)tr.magnification.num / tr.magnification.denom;
    place->repeat = LInstance_GetRepeatCount(instance);
    place->delta = LInstance_GetDelta(instance);
    /* Ask UPI for the handedness and quadrant, including mirrored
       rotations. Use the exact angle for magnitudes, never integer-rounded
       intermediate vertex coordinates. */
    tr.translation = LPoint_Set(0,0);
    tr.magnification.num = tr.magnification.denom = 1;
    LPoint ex = LPoint_Transform_Ex99(LPoint_Set(100000000,0),tr);
    LPoint ey = LPoint_Transform_Ex99(LPoint_Set(0,100000000),tr);
    double angle = fmod(fabs(tr.orientation),360.0) * M_PI / 180;
    place->c = fabs(cos(angle)) * (ex.x < 0 ? -1 : 1);
    place->s = fabs(sin(angle)) * (ex.y < 0 ? -1 : 1);
    place->sign = (double)ex.x*ey.y - (double)ex.y*ey.x < 0 ? -1 : 1;
    if (fabs(place->c) < 1e-14) place->c = 0;
    if (fabs(place->s) < 1e-14) place->s = 0;

    FillMaster *m;
    for (m = mask->masters; m; m = m->next)
        if (m->cell == cell)
        {
            if (m->loading)
            {
                mask->error = "Cyclic instance hierarchy. No circles created.";
                return 0;
            }
            place->master = m;
            return 1;
        }
    m = calloc(1, sizeof(*m));
    if (!m)
        return 0;
    place->master = m;
    m->cell = cell;
    m->next = mask->masters;
    mask->masters = m;
    m->loading = 1;

    LLayer layer;
    for (layer = LLayer_GetList(LCell_GetFile(cell)); layer; layer = LLayer_GetNext(layer))
    {
        if (LLayer_IsDerived(layer))
            continue;
        LObject obj;
        for (obj = LObject_GetList(cell, layer); obj; obj = LObject_GetNext(obj))
        {
            LShapeType type = LObject_GetShape(obj);
            if (type != LPolygon && type != LBox)
                continue;
            if (!RememberFillLayer(mask, layer))
                return 0;
            FillContour *p = calloc(1,sizeof(*p));
            if (!p)
                return 0;
            p->object = obj;
            p->layer = layer;
            p->next = m->contours;
            m->contours = p;
        }
    }
    LInstance sub;
    for (sub = LInstance_GetList(cell); sub; sub = LInstance_GetNext(sub))
    {
        FillPlacement *child = calloc(1,sizeof(*child));
        if (!child)
            return 0;
        child->next = m->children;
        m->children = child;
        if (!ReadFillPlacement(mask, sub, child))
            return 0;
    }
    LCellCacheStatus state = LCell_GetCacheStatus(cell);
    if (state == LCellUnresolved || state == LCellCycleBreaker || state == LCellDelayRead ||
        state == LCellReadInProgress || state == LCellDeleted)
    {
        mask->error = "Cannot read the complete instance hierarchy. No circles created.";
        return 0;
    }
    m->loading = 0;
    return 1;
}

/* Bounds restrict the search only. Compute them after layer filtering so
   remote labels and unrelated process layers cannot enlarge the lattice. */
static int PrepareFillPlacement(FillPlacement *place, LLayer layer)
{
    FillMaster *m = place->master;
    if (!m->ready)
    {
        FillContour *p;
        for (p = m->contours; p; p = p->next)
        {
            if (layer && layer != p->layer)
                continue;
            if (!ReadLayoutOutline(p->object, &p->polygon, 0, 0.05, 0))
                return 0;
            CloseLayoutOutline(&p->polygon);
            if (p->polygon.count < 3)
                return 0;
            int i;
            for (i = 0; i < p->polygon.count; i++)
                ExtendFillBounds(&p->bounds, p->polygon.points[i].x, p->polygon.points[i].y);
            MergeFillBounds(&m->bounds, p->bounds);
        }
        FillPlacement *child;
        for (child = m->children; child; child = child->next)
        {
            if (!PrepareFillPlacement(child, layer))
                return 0;
            MergeFillBounds(&m->bounds, child->bounds);
        }
        m->ready = 1;
    }
    if (!m->bounds.valid)
        return 1;
    int i;
    for (i = 0; i < 4; i++)
    {
        double x = (i & 1 ? m->bounds.x1 : m->bounds.x0) * place->scale;
        double y = (i & 2 ? m->bounds.y1 : m->bounds.y0) * place->scale * place->sign;
        ExtendFillBounds(&place->single, place->origin.x + x*place->c - y*place->s,
                                         place->origin.y + x*place->s + y*place->c);
    }
    double dx = fmax(0, place->repeat.x-1.0) * place->delta.x;
    double dy = fmax(0, place->repeat.y-1.0) * place->delta.y;
    place->bounds = place->single;
    place->bounds.x0 += fmin(0, dx);
    place->bounds.x1 += fmax(0, dx);
    place->bounds.y0 += fmin(0, dy);
    place->bounds.y1 += fmax(0, dy);
    return 1;
}

static int PickFillBoundaryLayer(FillBoundary *mask, LLayer *layer)
{
    *layer = NULL;
    if (mask->count <= 1)
        return 1;
    char (*names)[192] = calloc(mask->count, sizeof(*names));
    const char **choices = calloc(mask->count+1, sizeof(*choices));
    if (!names || !choices)
    {
        free(names);
        free(choices);
        return 0;
    }
    choices[0] = "All polygon and box layers (union)";
    int i;
    for (i = 0; i < mask->count; i++)
    {
        LLayer current = mask->layers[i];
        char name[128] = "";
        LLayer_GetName(current,name,sizeof(name));
        name[sizeof(name)-1] = 0;
        snprintf(names[i],sizeof(names[i]),"%s  [%d/%d]",name,
                 LLayer_GetLayerNumber(current),LLayer_GetPurposeNumber(current));
        choices[i+1] = names[i];
    }
    int pick = LDialog_PickList("Instance boundary layer",choices,mask->count+1,0);
    free(choices);
    free(names);
    if (pick < 0 || pick > mask->count)
    {
        mask->error = NULL;
        return 0;
    }
    if (pick)
        *layer = mask->layers[pick-1];
    return 1;
}

static int OpenFillBoundary(FillBoundary *mask, LObject boundary, LFile file)
{
    mask->file = file;
    if (LObject_GetShape(boundary) != LObjInstance)
    {
        mask->direct = boundary;
        LRect box = LObject_GetMbb(boundary);
        ExtendFillBounds(&mask->root.bounds,box.x0,box.y0);
        ExtendFillBounds(&mask->root.bounds,box.x1,box.y1);
        return 1;
    }
    mask->error = "Could not allocate instance boundary data.";
    if (!ReadFillPlacement(mask,LObject_GetInstance(boundary),&mask->root))
        return 0;
    LLayer layer;
    if (!PickFillBoundaryLayer(mask,&layer))
        return 0;
    mask->error = "Unreadable polygon in the selected boundary.";
    if (!PrepareFillPlacement(&mask->root,layer))
        return 0;
    if (!mask->root.bounds.valid)
    {
        mask->error = "No polygons or boxes found inside the instance.";
        return 0;
    }
    return 1;
}

static int WithinFillBounds(FillBounds b, double x, double y)
{
    return b.valid && x >= b.x0-1e-7 && x <= b.x1+1e-7 && y >= b.y0-1e-7 && y <= b.y1+1e-7;
}

/* Even-odd crossings on the actual closed outline. As for a direct shape,
   a center exactly on the edge does not qualify. */
static int InsideFillContour(const LayoutOutline *poly, double x, double y)
{
    int inside = 0, i, j = poly->count-1;
    for (i = 0; i < poly->count; j = i++)
    {
        DPoint a = poly->points[j], b = poly->points[i];
        double dx = b.x-a.x, dy = b.y-a.y;
        double cross = dx*(y-a.y) - dy*(x-a.x);
        if (fabs(cross) <= 1e-7*(fabs(dx)+fabs(dy)) &&
            x >= fmin(a.x,b.x)-1e-7 && x <= fmax(a.x,b.x)+1e-7 &&
            y >= fmin(a.y,b.y)-1e-7 && y <= fmax(a.y,b.y)+1e-7)
            return 0;
        if ((a.y > y) != (b.y > y) && ((cross > 0) == (dy > 0)))
            inside = !inside;
    }
    return inside;
}

/* Only test array elements whose individual bounds contain this point.
   Repetition pitch is measured along the containing cell's axes. */
static int FillRepeatRange(double value, double low, double high, long delta, long count,
                           long *first, long *last)
{
    if (!delta || count <= 1)
    {
        *first = *last = 0;
        return 1;
    }
    double a = (value-low)/delta, b = (value-high)/delta;
    double from = fmax(0, ceil(fmin(a,b)-1e-7)), to = fmin(count-1, floor(fmax(a,b)+1e-7));
    if (from > to)
        return 0;
    *first = (long)from;
    *last = (long)to;
    return 1;
}

static int InsideFillPlacement(const FillPlacement *place, double x, double y)
{
    long x0,x1,y0,y1,i,j;
    if (!WithinFillBounds(place->bounds,x,y) ||
        !FillRepeatRange(x,place->single.x0,place->single.x1,place->delta.x,place->repeat.x,&x0,&x1) ||
        !FillRepeatRange(y,place->single.y0,place->single.y1,place->delta.y,place->repeat.y,&y0,&y1))
        return 0;
    for (i = x0; i <= x1; i++)
    for (j = y0; j <= y1; j++)
    {
        /* Invert one placement at a time. Never round between levels. */
        double u = (x-place->origin.x-i*(double)place->delta.x)/place->scale;
        double v = (y-place->origin.y-j*(double)place->delta.y)/place->scale;
        double localX = u*place->c + v*place->s;
        double localY = (v*place->c - u*place->s)*place->sign;
        FillContour *p;
        for (p = place->master->contours; p; p = p->next)
            if (WithinFillBounds(p->bounds,localX,localY) && InsideFillContour(&p->polygon,localX,localY))
                return 1;
        FillPlacement *child;
        for (child = place->master->children; child; child = child->next)
            if (InsideFillPlacement(child,localX,localY))
                return 1;
    }
    return 0;
}

static int InsideFillBoundary(const FillBoundary *mask, LPoint center)
{
    if (mask->direct)
        return LObject_DistanceToPoint(mask->direct,center,mask->file) < 0;
    return InsideFillPlacement(&mask->root,center.x,center.y);
}
#endif
