#ifndef LEDIT_POLYGON_EXPORT_H
#define LEDIT_POLYGON_EXPORT_H
#include <errno.h>
#include <stdarg.h>

/* Format the report before touching the filesystem or changing windows.
   The selection belongs to the original layout window. */
typedef struct
{
    char *text;
    size_t length, capacity;
    int failed;
} PolygonReport;

static void AppendPolygonLine(PolygonReport *out, const char *format, ...)
{
    if (out->failed)
        return;
    char line[1024];
    va_list args;
    va_start(args,format);
    int n = vsnprintf(line,sizeof(line),format,args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(line) || out->length > (size_t)-1 - (size_t)n - 1)
    {
        out->failed = 1;
        return;
    }
    size_t needed = out->length + (size_t)n + 1;
    if (needed > out->capacity)
    {
        size_t capacity = out->capacity ? out->capacity : 4096;
        while (capacity < needed)
            capacity = capacity > (size_t)-1 / 2 ? needed : capacity * 2;
        char *text = realloc(out->text,capacity);
        if (!text)
        {
            out->failed = 1;
            return;
        }
        out->text = text;
        out->capacity = capacity;
    }
    memcpy(out->text + out->length,line,(size_t)n+1);
    out->length += (size_t)n;
}

/* Keep the raw UPI vertex chain separate: OutlineAppend suppresses duplicate
   points and ReadLayoutOutline inserts samples along curved edges. */
static int WritePolygonVertices(PolygonReport *out, LObject obj, double unit)
{
    LVertex first = LObject_GetVertexList(obj), v;
    long index = 0;
    int complete = first != NULL;
    AppendPolygonLine(out, "raw_columns index x_dbu y_dbu x_um y_um next_index chord_um edge\n");
    for (v = first; v; v = LVertex_GetNext(v))
    {
        LVertex next = LVertex_GetNext(v);
        LPoint a = LVertex_GetPoint(v), b = LVertex_GetPoint(next ? next : first);
        int curved = LVertex_HasCurve(v);
        index++;
        AppendPolygonLine(out, "raw %ld %ld %ld %.17g %.17g %ld %.17g %s\n",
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
                AppendPolygonLine(out, "arc_error %ld\n", index);
                complete = 0;
                continue;
            }
            LArcDirection exactDir = direction;
            DPoint exact = LVertex_GetCurveExactCenter(obj,v,radius,&exactDir);
            if (exactDir == INVALID)
                exact = OutlinePoint(center.x,center.y);
            AppendPolygonLine(out, "arc %ld %s %ld %ld %ld %ld %ld %ld %ld %.17g %.17g\n", index,
                    direction == CCW ? "CCW" : "CW", start.x,start.y,end.x,end.y,
                    radius,center.x,center.y,exact.x,exact.y);
        }
    }
    AppendPolygonLine(out, "raw_count %ld\n", index);
    return complete && index == LVertex_GetCount(obj);
}

static void WriteFilletCoordinates(PolygonReport *out, const char *label, const LayoutOutline *outline)
{
    int i;
    AppendPolygonLine(out, "%s_count %d\n", label, outline->count);
    for (i = 0; i < outline->count; i++)
        AppendPolygonLine(out, "%s %d %.17g %.17g %d\n", label, i+1, outline->points[i].x,
                outline->points[i].y, (int)outline->smooth[i]);
}

static int WritePolygonReport(PolygonReport *out, LCell cell, LObject obj, int number, double unit, double step)
{
    LLayer layer = LObject_GetLayer(cell,obj);
    AppendPolygonLine(out, "\nbegin_polygon %d\n", number);
    if (layer)
        AppendPolygonLine(out, "layer_purpose %d %d\n", LLayer_GetLayerNumber(layer), LLayer_GetPurposeNumber(layer));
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
        AppendPolygonLine(out, "fillet_source %s\n", base == &input ? "input" :
                inferred ? "inferred_then_retry_input" : "stored");
        WriteFilletCoordinates(out,"input",&input);
        if (base != &input)
            WriteFilletCoordinates(out,"recovered",base);
    }
    else
    {
        AppendPolygonLine(out, "fillet_source %s\n", ok ? "degenerate" : "unreadable");
        complete = 0;
    }
    FreeLayoutOutline(&input);
    FreeLayoutOutline(&recovered);
    AppendPolygonLine(out, "end_polygon %d\n",number);
    return complete;
}

/* Use standard append mode for old macro runtimes without fopen("wx").
   Skip existing names and check the opened stream before writing. */
static int SavePolygonText(const PolygonReport *report, char *path, size_t size,
                           char *problem, size_t problemSize)
{
    const char *folder = getenv("TEMP");
    if (!folder || !*folder)
        folder = getenv("TMP");
    if (!folder || !*folder)
    {
        snprintf(problem,problemSize,"TEMP and TMP are not set.");
        return 0;
    }
    unsigned long stamp = (unsigned long)time(NULL);
    int i;
    for (i = 0; i < 100; i++)
    {
        int length = snprintf(path,size,"%s\\LeditPolygon_%lu_%02d.txt",folder,stamp,i);
        if (length < 0 || (size_t)length >= size)
        {
            snprintf(problem,problemSize,"Temporary folder path is too long.");
            return 0;
        }
        errno = 0;
        FILE *existing = fopen(path,"rb");
        if (existing)
        {
            fclose(existing);
            continue;
        }
        if (errno != ENOENT)
        {
            int error = errno;
            snprintf(problem,problemSize,"File lookup failed (%d: %s)\n%s",error,strerror(error),path);
            return 0;
        }
        FILE *file = fopen(path,"ab");
        if (!file)
        {
            int error = errno;
            snprintf(problem,problemSize,"File creation failed (%d: %s)\n%s",error,strerror(error),path);
            return 0;
        }
        long position = fseek(file,0,SEEK_END) ? -1 : ftell(file);
        if (position > 0)
        {
            fclose(file);
            continue;
        }
        int failed = position < 0 || fwrite(report->text,1,report->length,file) != report->length;
        int error = errno;
        if (fclose(file) && !failed)
        {
            failed = 1;
            error = errno;
        }
        if (failed)
        {
            snprintf(problem,problemSize,"Write failed (%d: %s). File may be incomplete.\n%s",
                     error,strerror(error),path);
            return 0;
        }
        return 1;
    }
    snprintf(problem,problemSize,"No free report filename. Try again.");
    return 0;
}

static int ShowPolygonText(const PolygonReport *report)
{
    LWindow window = LWindow_NewTextWindow("",TEXT);
    if (!window || LWindow_SetText(window,report->text) != LStatusOK)
        return 0;
    LWindow_MakeVisible(window);
    return 1;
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
    const char *modes[] = {"L-Edit text window (copy or Save As)", "TXT file in TEMP"};
    int mode = LDialog_PickList("Polygon report destination",modes,2,0);
    if (mode < 0 || mode > 1)
        return;
    LDialogItem params[] = {{"Failed radius (um, optional)", ""}};
    if (!LDialog_MultiLineInputBox("Export polygon points",params,1))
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
    PolygonReport report = {0};
    PolygonReport *out = &report;
    double minimum = RoundedMinimumPointSpacing(file);
    double step = minimum + sqrt(2.0);
    AppendPolygonLine(out,"LeditPolygon 1\npolygon_count %d\num_per_dbu %.17g\n",count,unit);
    AppendPolygonLine(out,"min_spacing_dbu %.17g\narc_step_dbu %.17g\n",minimum,step);
    if (params[0].value[0])
        AppendPolygonLine(out,"radius_um %.17g\nradius_dbu %ld\n",microns,LFile_MicronsToIntU(file,microns));
    else
        AppendPolygonLine(out,"radius_um unknown\n");
    AppendPolygonLine(out,"arc_columns index direction start_x start_y end_x end_y radius cx cy exact_cx exact_cy (dbu)\n");
    AppendPolygonLine(out,"outline_columns index x_dbu y_dbu smooth\n");
    int number = 0;
    for (item = LSelection_GetList(); item && !report.failed; item = LSelection_GetNext(item))
    {
        LObject obj = LSelection_GetObject(item);
        if (obj && LObject_GetShape(obj) == LPolygon)
            incomplete += !WritePolygonReport(out,cell,obj,++number,unit,step);
    }
    AppendPolygonLine(out,"end_report %d\n",number);
    if (report.failed || number != count)
    {
        free(report.text);
        LDialog_AlertBox("Could not build the complete report. Try selecting fewer polygons.");
        return;
    }
    char path[1024], result[1400] = "", message[1700];
    if (mode == 1 && SavePolygonText(&report,path,sizeof(path),result,sizeof(result)))
        snprintf(result,sizeof(result),"Saved file:\n%s",path);
    else if (ShowPolygonText(&report))
    {
        size_t used = strlen(result);
        snprintf(result+used,sizeof(result)-used,"%sReport opened in L-Edit. Use Ctrl+A, Ctrl+C or Save As.",
                 used ? "\n" : "");
    }
    else if (mode == 0)
    {
        LDialog_AlertBox("Could not open an L-Edit text window. Select TXT file in TEMP to retry.");
        free(report.text);
        return;
    }
    else
    {
        snprintf(message,sizeof(message),"%s\nCould not open an L-Edit text window either.",result);
        LDialog_AlertBox(message);
        free(report.text);
        return;
    }
    free(report.text);
    snprintf(message,sizeof(message),"Exported %d polygons. Skipped %d other objects.\n"
             "Incomplete geometry: %d\n%s",number,skipped,incomplete,result);
    LDialog_AlertBox(message);
}
#endif
