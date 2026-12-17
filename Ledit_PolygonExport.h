#ifndef LEDIT_POLYGON_EXPORT_H
#define LEDIT_POLYGON_EXPORT_H
#include <errno.h>

/* Keep the raw UPI vertex chain separate: OutlineAppend suppresses duplicate
   points and ReadLayoutOutline inserts samples along curved edges. */
static int WritePolygonVertices(FILE *out, LObject obj, double unit)
{
    LVertex first = LObject_GetVertexList(obj), v;
    long index = 0;
    int complete = first != NULL;
    fprintf(out, "raw_columns index x_dbu y_dbu x_um y_um next_index chord_um edge\n");
    for (v = first; v; v = LVertex_GetNext(v))
    {
        LVertex next = LVertex_GetNext(v);
        LPoint a = LVertex_GetPoint(v), b = LVertex_GetPoint(next ? next : first);
        int curved = LVertex_HasCurve(v);
        index++;
        fprintf(out, "raw %ld %ld %ld %.17g %.17g %ld %.17g %s\n",
                index, a.x, a.y, a.x*unit, a.y*unit, next ? index+1 : 1L,
                hypot((double)b.x-a.x,(double)b.y-a.y)*unit, curved ? "arc" : "line");
        if (curved)
        {
            LPoint center, start, end;
            LCoord radius;
            LArcDirection direction;
            if (LVertex_GetCurveEX(obj,v,&center,&radius,&start,&end,&direction) != LStatusOK ||
                direction == INVALID)
            {
                fprintf(out, "arc_error %ld\n", index);
                complete = 0;
                continue;
            }
            LArcDirection exactDir = direction;
            DPoint exact = LVertex_GetCurveExactCenter(obj,v,radius,&exactDir);
            if (exactDir == INVALID)
                exact = OutlinePoint(center.x,center.y);
            fprintf(out, "arc %ld %s %ld %ld %ld %ld %ld %ld %ld %.17g %.17g\n", index,
                    direction == CCW ? "CCW" : "CW", start.x,start.y,end.x,end.y,
                    radius,center.x,center.y,exact.x,exact.y);
        }
    }
    fprintf(out, "raw_count %ld\n", index);
    return complete && index == LVertex_GetCount(obj);
}

static void WriteFilletCoordinates(FILE *out, const char *label, const LayoutOutline *outline)
{
    int i;
    fprintf(out, "%s_count %d\n", label, outline->count);
    for (i = 0; i < outline->count; i++)
        fprintf(out, "%s %d %.17g %.17g %d\n", label, i+1, outline->points[i].x,
                outline->points[i].y, (int)outline->smooth[i]);
}

static int WritePolygonReport(FILE *out, LCell cell, LObject obj, int number, double unit, double step)
{
    LLayer layer = LObject_GetLayer(cell,obj);
    fprintf(out, "\nbegin_polygon %d\n", number);
    if (layer)
        fprintf(out, "layer_purpose %d %d\n", LLayer_GetLayerNumber(layer), LLayer_GetPurposeNumber(layer));
    int complete = WritePolygonVertices(out,obj,unit);
    LayoutOutline input = {0}, recovered = {0};
    int ok = complete && ReadLayoutOutline(obj,&input,step,0,8*step);
    CloseLayoutOutline(&input);
    if (ok && input.count >= 3 && OutlineArea(&input) > 0)
    {
        int inferred = 0;
        LayoutOutline *base = &input;
        if (!LPolygon_HasCurve(obj))
            base = ResolveFilletInput(obj,&input,&recovered,FilletOutlineHash(&input,1),step,&inferred);
        fprintf(out, "fillet_source %s\n", base == &input ? "input" :
                inferred ? "inferred_then_retry_input" : "stored");
        WriteFilletCoordinates(out,"input",&input);
        if (base != &input)
            WriteFilletCoordinates(out,"recovered",base);
    }
    else
    {
        fprintf(out, "fillet_source %s\n", ok ? "degenerate" : "unreadable");
        complete = 0;
    }
    FreeLayoutOutline(&input);
    FreeLayoutOutline(&recovered);
    fprintf(out, "end_polygon %d\n",number);
    return complete;
}

static FILE *NewPolygonReport(char *path, size_t size)
{
    const char *folder = getenv("TEMP");
    if (!folder || !*folder)
        folder = getenv("TMP");
    if (!folder || !*folder)
        return NULL;
    unsigned long stamp = (unsigned long)time(NULL);
    int i;
    for (i = 0; i < 100; i++)
    {
        int length = snprintf(path,size,"%s\\LeditPolygon_%lu_%02d.txt",folder,stamp,i);
        if (length < 0 || (size_t)length >= size)
            return NULL;
        FILE *out = fopen(path,"wx");
        if (out)
            return out;
        if (errno != EEXIST)
            return NULL;
    }
    return NULL;
}

void ExportPolygonPoints(void)
{
    LCell cell = LCell_GetVisible();
    LSelection item;
    int count = 0, skipped = 0, incomplete = 0;
    if (!cell)
        return;
    for (item = LSelection_GetList(); item; item = LSelection_GetNext(item))
    {
        LObject obj = LSelection_GetObject(item);
        if (obj && LObject_GetShape(obj) == LPolygon)
            count++;
        else
            skipped++;
    }
    if (!count)
    {
        LDialog_AlertBox("Select one or more polygons in the current cell.");
        return;
    }
    LDialogItem params[] = {{"Failed radius (um, optional)", ""}};
    if (!LDialog_MultiLineInputBox("Export polygon points to TEMP",params,1))
        return;
    LFile file = LCell_GetFile(cell);
    double unit = LFile_IntUtoMicrons(file,1);
    if (!(unit > 0) || !isfinite(unit))
    {
        LDialog_AlertBox("Invalid design units.");
        return;
    }
    char *end;
    double microns = strtod(params[0].value,&end);
    while (*end == ' ' || *end == '\t')
        end++;
    if (params[0].value[0] && (*end || !isfinite(microns) || microns <= 0 ||
                               microns > LFile_IntUtoMicrons(file,WORLD_MAX)))
    {
        LDialog_AlertBox("Enter a positive radius in microns, or leave it blank.");
        return;
    }
    char path[1024], message[1280];
    FILE *out = NewPolygonReport(path,sizeof(path));
    if (!out)
    {
        LDialog_AlertBox("Cannot create the report in TEMP. Check the folder and write access.");
        return;
    }
    double minimum = RoundedMinimumPointSpacing(file);
    double step = minimum + sqrt(2.0);
    fprintf(out,"LeditPolygon 1\npolygon_count %d\num_per_dbu %.17g\n",count,unit);
    fprintf(out,"min_spacing_dbu %.17g\narc_step_dbu %.17g\n",minimum,step);
    if (params[0].value[0])
        fprintf(out,"radius_um %.17g\nradius_dbu %ld\n",microns,LFile_MicronsToIntU(file,microns));
    else
        fprintf(out,"radius_um unknown\n");
    fprintf(out,"arc_columns index direction start_x start_y end_x end_y radius cx cy exact_cx exact_cy (dbu)\n");
    fprintf(out,"outline_columns index x_dbu y_dbu smooth\n");
    int number = 0;
    for (item = LSelection_GetList(); item && !ferror(out); item = LSelection_GetNext(item))
    {
        LObject obj = LSelection_GetObject(item);
        if (obj && LObject_GetShape(obj) == LPolygon)
            incomplete += !WritePolygonReport(out,cell,obj,++number,unit,step);
    }
    fprintf(out,"end_report %d\n",number);
    int failed = ferror(out) || number != count;
    if (fclose(out) || failed)
        snprintf(message,sizeof(message),"Could not finish the report. File may be incomplete:\n%s",path);
    else
        snprintf(message,sizeof(message),"Exported %d polygons. Skipped %d other objects.\n"
                 "Incomplete geometry: %d\n%s",number,skipped,incomplete,path);
    LDialog_AlertBox(message);
}
#endif
