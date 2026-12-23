"""Run the actual two array commands against a small, read-only mock cell tree."""
from pathlib import Path
import tempfile
import subprocess

root = Path(__file__).resolve().parents[1]
outline = (root / "Ledit_Outline.h").read_text()
arrays = (root / "Ledit_Macros.c").read_text()
code = r"""
#define _USE_MATH_DEFINES
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "ldata.h"
#undef assert
#include <assert.h>

struct _LLayer { int id; } layers[2]={{0},{1}};
struct _LVertex { LPoint pt; LVertex next; } points[6];
union _LObject { struct { LShapeType type; LInstance inst; LObject next; LVertex vertex; LRect rect; }; };
struct _LCell { LObject shapes[2]; LInstance child; } cells[4];
struct _LInstance { LCell master; LTransform_Ex99 tr; LPoint repeat,delta; LInstance next; } inst[4];
union _LObject seedObject, boundaryObject, polygon, extra;
static LPoint origin;
static int picked, alerts, reversed, reads, size;
static LPoint made[5000];

LPoint LPoint_Set(long x,long y) { LPoint p; p.x=x; p.y=y; return p; }
LPoint LPoint_Transform_Ex99(LPoint p,LTransform_Ex99 t)
{
    double a=fabs(t.orientation)*M_PI/180;
    double y=t.orientation<0 ? -p.y : p.y;
    return LPoint_Set((long)round(p.x*cos(a)-y*sin(a)), (long)round(p.x*sin(a)+y*cos(a)));
}
#define LLayer_GetList(f) layers
#define LLayer_GetNext(l) ((l)==layers ? layers+1 : NULL)
#define LLayer_IsDerived(l) 0
#define LLayer_GetName(l,s,n) strcpy(s,"Test")
#define LLayer_GetLayerNumber(l) ((l)->id)
#define LLayer_GetPurposeNumber(l) 0
#define LObject_GetList(c,l) ((c)->shapes[(l)->id])
#define LObject_GetShape(o) ((o)->type)
#define LObject_GetNext(o) ((o)->next)
#define LObject_GetInstance(o) ((o)->inst)
#define LObject_GetVertexList(o) (reads++, (o)->vertex)
#define LObject_GetMbb(o) ((o)->rect)
#define LBox_GetRect(o) ((o)->rect)
#define LObject_DistanceToPoint(o,p,f) ((p).x>0 && (p).x<100 && (p).y>0 && (p).y<80 ? -1:1)
#define LVertex_GetNext(v) ((v)->next)
#define LVertex_GetPoint(v) ((v)->pt)
#define LVertex_HasCurve(v) 0
#define LVertex_GetCurveEX(o,v,c,r,a,b,d) LExists
#define LVertex_GetCurveExactCenter(o,v,r,d) OutlinePoint(0,0)
#define LCircle_GetRadius(o) 4
#define LCircle_GetCenter(o) origin
#define LInstance_GetCell(i) ((i)->master)
#define LInstance_GetList(c) ((c)->child)
#define LInstance_GetNext(i) ((i)->next)
#define LInstance_GetRepeatCount(i) ((i)->repeat)
#define LInstance_GetDelta(i) ((i)->delta)
#define LInstance_GetTransform_Ex99(i) ((i)->tr)
#define LCell_GetVisible() cells
#define LCell_GetCacheStatus(c) LCellNormal
#define LCell_GetFile(c) NULL
#define LFile_IntUtoMicrons(f,x) ((x)*.001)
#define LFile_MicronsToIntU(f,x) ((long)round((x)*1000))
#define LDialog_AlertBox(msg) (alerts++)
#define LDialog_PickList(a,b,c,d) (picked>0 ? 3-picked : picked)
#define LDisplay_Refresh() ((void)0)
#define LSelection_GetList() ((LSelection)1)
#define LSelection_GetNext(i) ((i)==(LSelection)1?(LSelection)2:NULL)
#define LSelection_GetObject(i) ((((i)==(LSelection)1)^reversed)?&seedObject:&boundaryObject)
typedef int OutputLayerChoice;
#define ChooseOutputLayer(c,m,p) 1
#define ReportSkippedOutputLayers(p) ((void)0)
#define ResolveObjectOutputLayer(c,p,obj) ((obj)==&seedObject?layers:NULL)
int LDialog_MultiLineInputBox(const char *title,LDialogItem data[],int n)
{
    strcpy(data[0].value,"0.002");
    if(n==2) strcpy(data[1].value,"17");
    return 1;
}
LObject LCircle_New(LCell cell,LLayer layer,LPoint p,LCoord r)
{
    assert(cell==cells && layer==layers && r==4 && size<5000);
    for(int i=0;i<size;i++) assert(made[i].x!=p.x || made[i].y!=p.y);
    made[size++]=p;
    return &seedObject;
}
int CountSelectedObjects(LSelection selection);
"""
code += outline[outline.index("typedef struct"):outline.index("    case LPie:")]
code += "default: return 0; } }\n"
code += outline[outline.index("void FreeLayoutOutline"):outline.index("double OutlineArea")]
code += '#include "Ledit_FillBoundary.h"\n'
code += arrays[arrays.index("\tint CountSelectedObjects"):arrays.index("\tdouble DistanceBetweenPoints")]
code += arrays[arrays.index("\tstatic int GetFillPair"):arrays.index("\t/* Convert an edge-to-edge gap")]
code += r"""
/* Independent analytic mask. The inner reflected 90 degree transform
   followed by 90 degrees maps (x,y) to (-10-x,-5+y). */
static int expected(double x,double y)
{
    double c=sqrt(3.)/2, s=0.5;
    double u=((x-101)*c+(y-53)*s)/1.5;
    double v=((y-53)*c-(x-101)*s)/1.5;
    if(picked!=1 && u>-80 && u<-65 && v>40 && v<50) return 1;
    if(picked==2) return 0;
    for(int i=0;i<2;i++){
        double a=-10-u-140*i,b=v+5;
        if(a>0 && b>0 && a<100 && b<80 && (a<30 || b<20)) return 1;
    }
    return 0;
}
static void verifySample(double x,double y,int *hits)
{
    x=round(x); y=round(y);
    if(!expected(x,y) || (x==origin.x && y==origin.y)) return;
    (*hits)++;
    for(int i=0;i<size;i++) if(made[i].x==x && made[i].y==y) return;
    assert(0);
}
static void run(int rings)
{
    size=alerts=reads=0;
    if(rings) FillShapeWithConcentricRings();
    else FillShapeWithHexagonalArray();
    fprintf(stderr,"rings=%d picked=%d reversed=%d alerts=%d size=%d reads=%d\n",rings,picked,reversed,alerts,size,reads);
    assert(!alerts && size>0 && reads==(picked==2 ? 0:1));
    int hits=0;
    if(rings){
        for(int i=1;i<120;i++){
            int n=(int)(2*M_PI*i);
            for(int j=0;j<n;j++){
                double t=17*M_PI/180+j*2*M_PI/n;
                verifySample(origin.x+10*i*cos(t),origin.y+10*i*sin(t),&hits);
            }
        }
    } else {
        for(int j=-120;j<120;j++) for(int i=-120;i<120;i++)
            verifySample(origin.x+10*i+(j%2?5:0),origin.y+5*sqrt(3.)*j,&hits);
    }
    assert(hits==size);
}
int main(void)
{
    int xy[][2]={{0,0},{100,0},{100,20},{30,20},{30,80},{0,80}};
    for(int i=0;i<6;i++){
        points[i].pt=LPoint_Set(xy[i][0],xy[i][1]);
        if(i<5) points[i].next=&points[i+1];
    }
    polygon.type=LPolygon; polygon.vertex=points;
    cells[3].shapes[0]=&polygon;
    extra.type=LBox; extra.rect.x0=-80; extra.rect.x1=-65; extra.rect.y0=40; extra.rect.y1=50;
    cells[1].shapes[1]=&extra;
    seedObject.type=LCircle; boundaryObject.type=LObjInstance; boundaryObject.inst=inst;
    for(int i=0;i<3;i++){
        cells[i].child=&inst[i];
        inst[i].master=&cells[i+1];
        inst[i].repeat=LPoint_Set(1,1);
    }
    inst[0].tr=(LTransform_Ex99){LPoint_Set(101,53),30,{3,2}};
    inst[1].tr=(LTransform_Ex99){LPoint_Set(10,-20),90,{1,2}};
    inst[1].repeat.x=2; inst[1].delta.x=-140;
    inst[2].tr=(LTransform_Ex99){LPoint_Set(30,40),-90,{2,1}};
    inst[3]=inst[2]; inst[2].next=&inst[3]; /* coincident references */
    struct _LInstance before[4]; memcpy(before,inst,sizeof(inst));
    for(picked=0;picked<3;picked++) for(reversed=0;reversed<2;reversed++){
        origin=reversed ? LPoint_Set(500,-250) : LPoint_Set(52,39);
        run(0); run(1);
    }
    assert(!memcmp(before,inst,sizeof(inst)));
    /* A simple unrotated L must reject its notch and exact edges. */
    FillBoundary plain={0};
    boundaryObject.inst=&inst[2];
    inst[2].tr=(LTransform_Ex99){LPoint_Set(0,0),-360,{1,1}};
    inst[2].repeat=LPoint_Set(1,2); inst[2].delta=LPoint_Set(0,100);
    assert(OpenFillBoundary(&plain,&boundaryObject,NULL));
    assert(InsideFillBoundary(&plain,LPoint_Set(10,-55)));
    assert(InsideFillBoundary(&plain,LPoint_Set(10,45)));
    assert(!InsideFillBoundary(&plain,LPoint_Set(55,-55)));
    assert(!InsideFillBoundary(&plain,LPoint_Set(30,-55)));
    ReleaseFillBoundary(&plain);
    boundaryObject.inst=inst; inst[2]=before[2];
    reversed=0; picked=-1; size=alerts=0;
    FillShapeWithHexagonalArray(); assert(!size && !alerts);
    picked=0; cells[3].child=&inst[0];
    FillShapeWithConcentricRings(); assert(!size && alerts==1);
    cells[3].child=NULL; inst[2].master=NULL;
    FillShapeWithHexagonalArray(); assert(!size && alerts==2);
    inst[2].master=&cells[3]; cells[3].shapes[0]=cells[1].shapes[1]=NULL;
    FillShapeWithHexagonalArray(); assert(!size && alerts==3);
    boundaryObject.type=LBox; boundaryObject.rect.x1=100; boundaryObject.rect.y1=80;
    origin=LPoint_Set(50,40); alerts=0;
    FillShapeWithHexagonalArray(); assert(size>0 && !alerts);
    size=0; FillShapeWithConcentricRings(); assert(size>0 && !alerts);
    puts("Nested fill, inverse transforms, repeats, layer selection, cancellation and direct masks passed.");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp,"fill.c").write_text(code)
    subprocess.run(["cl","/nologo","/std:c11","/wd4819","/I",str(root),"fill.c"],cwd=tmp,check=True)
    subprocess.run([str(Path(tmp,"fill.exe"))],cwd=tmp,check=True)
