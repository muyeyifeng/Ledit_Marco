"""Run the read-only polygon export with mocked UPI selection and native arcs."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
outline = (root / "Ledit_Outline.h").read_text()
fillet = (root / "Ledit_Fillet.h").read_text()
code = r"""
#define _USE_MATH_DEFINES
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include "ldata.h"
#undef assert
#include <assert.h>
struct _LVertex { LPoint point; LVertex next; int arc; };
union _LObject { struct { LVertex first; long count; LShapeType type; }; };
struct _LSelection { LObject obj; LSelection next; } picks[3];
static unsigned char blob[1024];
static unsigned int bytes;
static int pass, mode, windows, deny, fileCalls;
static char *display;
#include <errno.h>
int LDialog_PickList(const char *title, const char *options[], int n, int initial)
{
    assert(n==2 && initial==0);
    return mode;
}
LWindow LWindow_NewTextWindow(const char *path,LWindowType type)
{
    assert(type==TEXT);
    return (LWindow)1;
}
LStatus LWindow_SetText(LWindow w,const char *text)
{
    free(display);
    display=malloc(strlen(text)+1);
    assert(display);
    strcpy(display,text);
    windows++;
    return LStatusOK;
}
LStatus LWindow_MakeVisible(LWindow w) { return LStatusOK; }
static FILE *tryFile(const char *path,const char *access)
{
    fileCalls++;
    if(deny && access[0]=='a') { errno=EACCES; return NULL; }
    return fopen(path,access);
}
#define fopen tryFile
#define LObject_GetVertexList(o) ((o)->first)
#define LVertex_GetCount(o) ((o)->count)
#define LVertex_GetNext(v) ((v)->next)
#define LVertex_GetPoint(v) ((v)->point)
#define LVertex_HasCurve(v) ((v)->arc)
#define LPolygon_HasCurve(o) ((o)->first->arc)
#define LObject_GetShape(o) ((o)->type)
#define LBox_GetRect(o) ((LRect){0})
#define LCircle_GetCenter(o) ((LPoint){0})
#define LCircle_GetRadius(o) 1
#define LObject_GetLayer(c,o) ((LLayer)1)
#define LLayer_GetLayerNumber(l) 17
#define LLayer_GetPurposeNumber(l) 3
#define LCell_GetVisible() ((LCell)1)
#define LCell_GetFile(c) ((LFile)1)
#define LSelection_GetList() picks
#define LSelection_GetNext(s) ((s)->next)
#define LSelection_GetObject(s) ((s)->obj)
#define LFile_IntUtoMicrons(f,x) ((x)*0.0005)
#define LFile_MicronsToIntU(f,x) ((long)round((x)*2000))
#define LDialog_AlertBox(s) puts(s)
#define LEntity_PropertyExists(e,p) (bytes?LStatusOK:LPropertyNotFound)
#define LEntity_GetPropertyValueSize(e,p) bytes
#define LEntity_GetPropertyValue(e,p,d,n) (memcpy(d,blob,n),LStatusOK)
#define LEntity_AssignBlobProperty(e,p,d,n) (bytes=(n),memcpy(blob,d,n),LStatusOK)
int LDialog_MultiLineInputBox(const char *name,LDialogItem p[],int n)
{
    if(pass==0) strcpy(p->value,"0.375");
    return pass<2;
}
LStatus LVertex_GetCurveEX(LObject o,LVertex v,LPoint *center,LCoord *radius,
                            LPoint *a,LPoint *b,LArcDirection *dir)
{
    center->x=center->y=0; *radius=1000;
    *a=v->point; *b=v->next->point; *dir=CCW;
    return LStatusOK;
}
#define LVertex_GetCurveExactCenter(o,v,r,d) OutlinePoint(0,0)
"""
code += outline[outline.index("typedef struct"):outline.index("    case LPie:")]
code += "default: return 0; } }\n"
code += outline[outline.index("void FreeLayoutOutline"):outline.index("int ReadLayoutDistance")]
code += fillet[fillet.index("#define ROUNDED_MAX_TURN"):fillet.index("int BuildRoundedOutline")]
code += fillet[fillet.index("double FilletTurnAt"):fillet.index('#include "Ledit_CrescentFillet.h"')]
code += fillet[fillet.index("#define FILLET_SOURCE_PROPERTY"):fillet.index("RoundedPolygonResult CreateRoundedPolygon")]
code += fillet[fillet.index("double RoundedMinimumPointSpacing"):fillet.index("void RoundSelectedCorners")]
code += r"""
#include "Ledit_PolygonExport.h"
int main(void)
{
    struct _LVertex v[8]={0};
    long xy[][2]={{-20,0},{-20,0},{2000,0},{2000,1000},{-20,1000},
                  {1000,0},{0,1000},{0,0}};
    for(int i=0;i<8;i++){
        v[i].point.x=xy[i][0]; v[i].point.y=xy[i][1];
        if(i!=4 && i!=7) v[i].next=v+i+1;
    }
    v[5].arc=1;
    union _LObject obj[3]={0};
    obj[0].first=v; obj[0].count=5; obj[0].type=LPolygon;
    obj[1].first=v+5; obj[1].count=3; obj[1].type=LPolygon;
    obj[2].type=LCircle;
    for(int i=0;i<3;i++){
        picks[i].obj=obj+i;
        if(i<2) picks[i].next=picks+i+1;
    }
    LayoutOutline selected={0}, stored={0};
    assert(ReadLayoutOutline(obj,&selected,22,0,176));
    for(int i=0;i<selected.count;i++) assert(OutlineAppend(&stored,selected.points[i]));
    stored.points[0].x=-40.125;
    stored.smooth[1]=1;
    SaveFilletSource(obj,&stored,&selected);
    FreeLayoutOutline(&stored);
    FreeLayoutOutline(&selected);
    mode=0;
    ExportPolygonPoints();
    assert(windows==1 && fileCalls==0 && strstr(display,"end_report 2\n"));
    char *reference=malloc(strlen(display)+1);
    assert(reference);
    strcpy(reference,display);
    mode=1;
    deny=1;
    ExportPolygonPoints();
    assert(windows==2 && fileCalls>0 && !strcmp(reference,display));
    deny=0;
    for(pass=0;pass<3;pass++) ExportPolygonPoints();
    assert(windows==2);
    mode=-1; pass=0;
    ExportPolygonPoints();
    assert(windows==2);
    PolygonReport big={0};
    for(int i=0;i<100000;i++) AppendPolygonLine(&big,"raw %d 100 200\n",i);
    assert(big.length>1000000 && !big.failed && strstr(big.text,"raw 99999 100 200"));
    free(big.text);
    free(reference);
    free(display);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "export.c").write_text(code)
    subprocess.run(["cl", "/nologo", "/std:c11", "/wd4819", "/I", str(root), "export.c"],
                   cwd=tmp, check=True)
    subprocess.run([str(path / "export.exe")], cwd=tmp, env=dict(os.environ, TEMP=tmp), check=True)
    reports = [f.read_text() for f in path.glob("LeditPolygon_*.txt")]
    assert len(reports) == 2
    assert sum("radius_dbu 750\n" in s for s in reports) == 1
    assert sum("radius_um unknown\n" in s for s in reports) == 1
    for s in reports:
        assert "polygon_count 2\n" in s and "min_spacing_dbu 20\n" in s
        assert "raw 1 -20 0 -0.01 0 2 0 line" in s and "raw_count 5" in s
        assert "raw 5 -20 1000 -0.01 0.5 1 0.5 line" in s
        assert "fillet_source stored\ninput_count 4" in s
        assert "recovered 1 -40.125 0 0" in s and "recovered 2 2000 0 1" in s
        assert "arc 1 CCW 1000 0 0 1000 1000 0 0 0 0" in s
        assert "fillet_source input" in s and s.endswith("end_report 2\n")
    print("Polygon export checks passed.")
