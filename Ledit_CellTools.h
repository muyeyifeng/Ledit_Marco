#ifndef LEDIT_CELL_TOOLS_H
#define LEDIT_CELL_TOOLS_H

typedef struct
{
    LCell cell;
    char name[MAX_CELL_NAME], target[MAX_CELL_NAME];
    int depth, distance, direct, changed;
    DepthName oldTag, newTag;
    int tagged;
} CellNode;

typedef struct { int parent, child; } CellLink;
typedef struct
{
    CellNode *nodes;
    CellLink *links;
    int count, edges, capacity, unresolved;
} CellGraph;

static int CellIndex(const CellGraph *g, LCell cell)
{
    int i;
    for (i = 0; i < g->count; i++)
        if (g->nodes[i].cell == cell)
            return i;
    return -1;
}

static int LoadCellGraph(LFile file, CellGraph *g)
{
    LCell cell;
    int count = 0, i;
    for (cell = LCell_GetList(file); cell; cell = LCell_GetNext(cell))
        count++;
    g->nodes = calloc(count, sizeof(*g->nodes));
    if (!g->nodes)
        return 0;
    for (cell = LCell_GetList(file); cell; cell = LCell_GetNext(cell))
    {
        MacroUndoTag backup;
        if (ReadMacroUndoTag((LEntity)cell, MACRO_UNDO_BACKUP, &backup) && backup.id == 0)
            continue;
        if (g->count >= count)
            return 0;
        CellNode *node = &g->nodes[g->count++];
        node->cell = cell;
        LCell_GetName(cell, node->name, sizeof(node->name));
        if (!node->name[0] || node->name[MAX_CELL_NAME-1])
            return 0;
    }
    for (i = 0; i < g->count; i++)
    {
        LInstance inst;
        for (inst = LInstance_GetList(g->nodes[i].cell); inst; inst = LInstance_GetNext(inst))
        {
            int child = CellIndex(g, LInstance_GetCell(inst));
            if (child < 0)
            {
                g->unresolved++;
                continue;
            }
            if (g->edges == g->capacity)
            {
                if (g->capacity > INT_MAX / 2)
                    return 0;
                int cap = g->capacity ? 2*g->capacity : 64;
                CellLink *links = realloc(g->links, (size_t)cap * sizeof(*links));
                if (!links)
                    return 0;
                g->links = links;
                g->capacity = cap;
            }
            g->links[g->edges++] = (CellLink){i,child};
        }
        LCellCacheStatus state = LCell_GetCacheStatus(g->nodes[i].cell);
        if (state == LCellUnresolved || state == LCellCycleBreaker || state == LCellDelayRead ||
            state == LCellReadInProgress || state == LCellDeleted)
            g->unresolved++;
    }
    return 1;
}

/* Edges run from a containing cell to its master. A leaf starts at zero.
   An improvement on pass N implies a cycle, including a self-reference. */
static int ComputeCellDepths(CellGraph *g)
{
    int pass, i;
    for (pass = 0; pass < g->count; pass++)
    {
        int changed = 0;
        for (i = 0; i < g->edges; i++)
        {
            CellLink e = g->links[i];
            int depth = g->nodes[e.child].depth + 1;
            if (g->nodes[e.parent].depth < depth)
            {
                g->nodes[e.parent].depth = depth;
                changed = 1;
            }
        }
        if (!changed)
            return 1;
    }
    return 0;
}

static int TraceCellParents(CellGraph *g, int target)
{
    int i, pass, count = 0;
    for (i = 0; i < g->count; i++)
    {
        g->nodes[i].distance = i == target ? 0 : -1;
        g->nodes[i].direct = 0;
    }
    for (pass = 0; pass < g->count; pass++)
    {
        int changed = 0;
        for (i = 0; i < g->edges; i++)
        {
            CellLink e = g->links[i];
            CellNode *parent = &g->nodes[e.parent];
            if (pass == 0 && e.child == target)
                parent->direct++;
            if (g->nodes[e.child].distance == pass && parent->distance < 0)
            {
                parent->distance = pass + 1;
                count++;
                changed = 1;
            }
        }
        if (!changed)
            break;
    }
    return count;
}

static void BrowseCellParents(CellGraph *g, int current)
{
    const char **items = calloc(g->count, sizeof(*items));
    int *indices = calloc(g->count, sizeof(*indices));
    if (!items || !indices)
        LDialog_AlertBox("Not enough memory for the cell list.");
    else
    {
        int i, n = 0, depth;
        for (i = 0; i < g->count; i++)
        {
            LCell_GetFullName(g->nodes[i].cell, g->nodes[i].target, MAX_CELL_NAME);
            items[i] = g->nodes[i].target;
        }
        int target = LDialog_PickList("Find references to cell", items, g->count, current);
        if (target >= 0 && target < g->count)
        {
            TraceCellParents(g, target);
            for (depth = 1; depth < g->count; depth++)
            {
                int before = n;
                for (i = 0; i < g->count; i++)
                {
                    CellNode *p = &g->nodes[i];
                    if (p->distance != depth)
                        continue;
                    if (depth == 1)
                        snprintf(p->target, MAX_CELL_NAME, "Direct (%d instances)  %s", p->direct, p->name);
                    else
                        snprintf(p->target, MAX_CELL_NAME, "Indirect (%d levels)  %s", depth, p->name);
                    items[n] = p->target;
                    indices[n++] = i;
                }
                if (n == before)
                    break;
            }
            if (!n)
                LDialog_AlertBox("No parent cells found in this design.");
            else
            {
                int selected = LDialog_PickList("Parent cells - OK opens cell", items, n, 0);
                if (selected >= 0 && selected < n &&
                    LCell_MakeVisible(g->nodes[indices[selected]].cell) != LStatusOK)
                    LDialog_AlertBox("Could not open this parent cell.");
            }
        }
    }
    free(items);
    free(indices);
}

static int ExcludedDepthName(const char *name)
{
    char upper[MAX_CELL_NAME];
    int i;
    for (i = 0; name[i] && i < MAX_CELL_NAME-1; i++)
        upper[i] = name[i] >= 'a' && name[i] <= 'z' ? name[i]-32 : name[i];
    upper[i] = 0;
    return strstr(upper, "AKM") || strstr(upper, "LOGO") || strstr(upper, "ID");
}

static int PlanDepthNamesEx(LFile file, CellGraph *g, int replaceLeading)
{
    int count = 0, i, j;
    for (i = 0; i < g->count; i++)
    {
        CellNode *p = &g->nodes[i];
        const char *base;
        int len;
        if (ExcludedDepthName(p->name) || LCell_GetFile(p->cell) != file ||
            LCell_GetLock(p->cell) || LCell_IsFromTdbLib(p->cell) ||
            LCell_IsTCell(p->cell) || LCell_IsGenerator(p->cell))
            continue;
        p->tagged = ReadDepthName(p->cell, &p->oldTag);
        if (!p->tagged && LEntity_PropertyExists((LEntity)p->cell, DEPTH_NAME_PROPERTY) != LPropertyNotFound)
            return -1;
        if (replaceLeading)
        {
            const char *rest = p->name;
            while (*rest >= '0' && *rest <= '9')
                rest++;
            if (rest > p->name && *rest == '_' && rest[1] != '\0')
            {
                base = rest + 1;
                len = snprintf(p->target, sizeof(p->target), "%d_%s", p->depth, base);
            }
            else if (rest > p->name && *rest != '\0' && *rest != '_')
            {
                base = rest;
                len = snprintf(p->target, sizeof(p->target), "%d%s", p->depth, base);
            }
            else
            {
                base = p->name;
                len = snprintf(p->target, sizeof(p->target), "%d_%s", p->depth, base);
            }
        }
        else
        {
            base = p->tagged && !strcmp(p->oldTag.assigned, p->name) ? p->oldTag.base : p->name;
            len = snprintf(p->target, sizeof(p->target), "%d_%s", p->depth, base);
        }
        if (len < 0 || len >= MAX_CELL_NAME)
            return -1;
        if (!strcmp(p->target, p->name))
            continue;
        if (LCell_Find(file, p->target))
            return -1;
        for (j = 0; j < i; j++)
            if (g->nodes[j].changed && !strcmp(g->nodes[j].target, p->target))
                return -1;
        strcpy(p->newTag.base, base);
        strcpy(p->newTag.assigned, p->target);
        p->changed = 1;
        count++;
    }
    return count;
}

static int PlanDepthNames(LFile file, CellGraph *g)
{
    return PlanDepthNamesEx(file, g, 0);
}

static int ApplyDepthNames(LFile file, CellGraph *g)
{
    int i, failed = 0;
    for (i = 0; i < g->count; i++)
    {
        CellNode *p = &g->nodes[i];
        if (!p->changed)
            continue;
        if (LEntity_AssignBlobProperty((LEntity)p->cell, DEPTH_NAME_PROPERTY,
                                       &p->newTag, sizeof(p->newTag)) != LStatusOK)
            break;
        p->changed = 2;
        if (LCell_SetName(file, p->cell, p->target) != LStatusOK)
            break;
        p->changed = 3;
        char actual[MAX_CELL_NAME] = "";
        LCell_GetName(p->cell, actual, sizeof(actual));
        actual[MAX_CELL_NAME-1] = 0;
        if (strcmp(actual, p->target))
            break;
    }
    if (i == g->count)
        return 1;
    for (; i >= 0; i--)
    {
        CellNode *p = &g->nodes[i];
        if (p->changed < 2)
            continue;
        if (p->changed == 3 && LCell_SetName(file, p->cell, p->name) != LStatusOK)
        {
            failed++;
            continue;
        }
        LStatus status = p->tagged ?
            LEntity_AssignBlobProperty((LEntity)p->cell, DEPTH_NAME_PROPERTY, &p->oldTag, sizeof(p->oldTag)) :
            LEntity_DeleteProperty((LEntity)p->cell, DEPTH_NAME_PROPERTY);
        if (status != LStatusOK)
            failed++;
    }
    return failed ? -1 : 0;
}

static void RenameByCellDepth(LFile file, CellGraph *g, int replaceLeading)
{
    if (g->unresolved || !ComputeCellDepths(g))
    {
        LDialog_AlertBox("Unresolved references or cyclic hierarchy. No cells renamed.");
        return;
    }
    int count = PlanDepthNamesEx(file, g, replaceLeading);
    if (count <= 0)
    {
        LDialog_AlertBox(count < 0 ? "Name conflict, invalid metadata or name too long. No changes." :
                                    "No eligible cells need renaming.");
        return;
    }
    char (*rows)[2*MAX_CELL_NAME+8] = calloc(count, sizeof(*rows));
    const char **items = calloc(count+2, sizeof(*items));
    if (rows && items)
    {
        int i, n = 0;
        char apply[120];
        snprintf(apply, sizeof(apply), "APPLY %d renames (%d unchanged/excluded) - no macro undo",
                 count, g->count-count);
        items[0] = "Cancel - preview only";
        items[1] = apply;
        for (i = 0; i < g->count; i++)
            if (g->nodes[i].changed)
            {
                snprintf(rows[n], sizeof(rows[n]), "%s -> %s", g->nodes[i].name, g->nodes[i].target);
                items[n+2] = rows[n];
                n++;
            }
        if (LDialog_PickList("Review all cell names - choose APPLY to rename", items, count+2, 0) == 1)
        {
            int result = ApplyDepthNames(file, g);
            LDialog_AlertBox(result > 0 ? "Cell names updated." : result == 0 ?
                "Rename failed. Changes rolled back." : "Rollback incomplete. Check names before saving.");
            LDisplay_Refresh();
        }
    }
    else
        LDialog_AlertBox("Not enough memory for the rename preview.");
    free(items);
    free(rows);
}

void CellHierarchyTools(void)
{
    LCell current = LCell_GetVisible();
    if (!current)
        return;
    const char *options[] = {
        "Find parent cells",
        "Rename by depth: replace leading number (5_Base -> 0_Base)",
        "Rename by depth: prepend prefix (5_Base -> 0_5_Base)"
    };
    int mode = LDialog_PickList("Cell hierarchy", options, 3, 0);
    if (mode < 0 || mode > 2)
        return;
    LFile file = LCell_GetFile(current);
    CellGraph g = {0};
    if (!LoadCellGraph(file, &g) || CellIndex(&g, current) < 0)
        LDialog_AlertBox("Could not read the cell list.");
    else if (mode == 0)
    {
        if (g.unresolved)
            LDialog_AlertBox("Some references are unavailable. Results may be incomplete.");
        BrowseCellParents(&g, CellIndex(&g, current));
    }
    else
        RenameByCellDepth(file, &g, mode == 1);
    free(g.nodes);
    free(g.links);
}
#endif
