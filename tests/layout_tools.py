"""Compile the C body of all UPI modules in an MSVC developer shell."""
from pathlib import Path
import subprocess
import re
import tempfile
import os

root = Path(__file__).resolve().parents[1]
cc = os.environ.get("CC", "cl")
compiler = [cc, "cc"] if Path(cc).stem=="zig" else [cc]
msvc = Path(cc).stem=="cl"
with tempfile.TemporaryDirectory() as tmp:
    modules = []
    for path in root.glob("Ledit_*Macros.c"):
        code = path.read_text()
        body = code[code.index("#include"):code.rindex("} /* End")]
        Path(tmp, path.name).write_text("#define _USE_MATH_DEFINES\n" + body)
        modules.append(path.name)
    for legacy in (0, 1):
        commands = []
        for module in modules:
            body = Path(tmp, module).read_text()
            body = re.sub(r"#if LEDIT_LEGACY_MENU(.*?)#else(.*?)#endif",
                          lambda m: m[1 if legacy else 2], body, flags=re.S)
            for label, func in re.findall(r'LMacro_Register\("([^"]+)", "([^"]+)"\);', body):
                assert re.fullmatch(r'(?:[A-Z][a-z0-9]*|AH|BAR)(?:_(?:[A-Z][a-z0-9]*|AH|BAR))+',label), label
                assert label not in commands and (f"void {func}(" in body or
                       f"DEFINE_UNDOABLE_MACRO({func}," in body or func in
                       ("BuildAHQuarter", "BuildP2Bar", "CellHierarchyTools", "BatchCellBias",
                        "ClearAllShapeProperties", "FindSmallShapes", "FindSmallCorners", "ExportPolygonPoints")), (label, func)
                commands.append(label)
        assert len(commands) == (44 if legacy else 30), commands
        assert commands == sorted(commands, key=lambda s: (s.lower(), s)), commands
        flags = (["/nologo","/std:c11","/wd4819","/Zs",f"/DLEDIT_LEGACY_MENU={legacy}","/I"]
                 if msvc else ["-std=gnu11","-include","stdint.h","-c",f"-DLEDIT_LEGACY_MENU={legacy}","-I"])
        for module in modules:
            subprocess.run(compiler+flags+[str(root),module],cwd=tmp,check=True)

def block(filename, start, end):
    body = (root / filename).read_text()
    a = body.index(start)
    return body[a:body.index(end, a)]

code = r"""
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ldata.h"
#undef assert
#include <assert.h>
"""
undo = "Ledit_MacroUndo.h"
cells = "Ledit_CellTools.h"
code += block(undo, "#define DEPTH_NAME_PROPERTY", "static void ReadMacroUndoOwner")
code += r"""
struct _LCell { char name[MAX_CELL_NAME]; DepthName prop; int tagged; };
static struct _LCell cells[6];
static LCell failAt;
#define LCell_GetFile(c) NULL
#define LCell_GetName(c,out,n) strcpy(out,(c)->name)
#define LCell_GetLock(c) 0
#define LCell_IsFromTdbLib(c) 0
#define LCell_IsTCell(c) 0
#define LCell_IsGenerator(c) 0
#define LEntity_PropertyExists(c,k) (((LCell)c)->tagged ? LStatusOK : LPropertyNotFound)
unsigned int LEntity_GetPropertyValueSize(LEntity entity, const char *name)
{
    return ((LCell)entity)->tagged ? sizeof(DepthName) : 0;
}
LStatus LEntity_GetPropertyValue(LEntity entity, const char *name, void *dest, unsigned int n)
{
    memcpy(dest,&((LCell)entity)->prop,n);
    return LStatusOK;
}
#define LEntity_AssignBlobProperty(c,k,data,n) StoreDepth((LCell)(c), data)
static LStatus StoreDepth(LCell c, DepthName *tag)
{
    c->prop = *tag;
    c->tagged = 1;
    return LStatusOK;
}
#define LEntity_DeleteProperty(c,k) (((LCell)c)->tagged = 0, LStatusOK)
LStatus LCell_SetName(LFile f, LCell c, const char *name)
{
    if (failAt == c) return LExists;
    strcpy(c->name,name);
    return LStatusOK;
}
LCell LCell_Find(LFile f, const char *name)
{
    for(int i=0;i<6;i++) if (!strcmp(name,cells[i].name)) return cells+i;
    return NULL;
}
"""
code += block(cells, "typedef struct", "static int CellIndex")
code += block(cells, "static int ComputeCellDepths", "static void BrowseCellParents")
code += block(cells, "static int ExcludedDepthName", "static void RenameByCellDepth")
code += block("Ledit_Outline.h", "DPoint OutlinePoint", "int OutlineAppend(")
code += block("Ledit_Macros.c", "\tint ShapeMoments(", "\tint ReadShapeCenter(")
code += block("Ledit_Macros.c", "\tDPoint centerPole;", "\tvoid DrawCircleAtSelectionCenter(")
code += block("Ledit_Inspection.h", "typedef struct", "static int FindPolygonKinks")
code += block("Ledit_Scale.h", "static int LayoutScaleRatio", "static int ScaleLayoutItem")
code += r"""
static LTransform_Ex99 captured;
static LPoint capturedDelta;
struct _LInstance { LTransform_Ex99 t; LPoint repeat, delta; };
#define LInstance_GetCell(i) (cells+1)
#define LInstance_GetLock(i) 0
#define LInstance_GetRepeatCount(i) ((i)->repeat)
#define LInstance_GetDelta(i) ((i)->delta)
#define LInstance_GetTransform_Ex99(i) ((i)->t)
#define CreateTrackedInstance(c,i,t,d) (captured=(t),capturedDelta=(d),1)
LPoint LPoint_Set(LCoord x,LCoord y) { LPoint p; p.x=x; p.y=y; return p; }
"""
code += block("Ledit_Macros.c", "\tstatic int CopyPlacedInstance", "\tstatic int ChoosePlacementOutput")
code += r"""
static int pick, defaultLayer;
static int written;
static LTransform_Ex99 shapeTransform;
struct _LLayer { int number; };
static struct _LLayer mockLayers[2] = {{1},{2}};
#define LLayer_IsDerived(l) 0
#define LLayer_GetParametersEx1512(l,p) (memset(p,0,sizeof(*(p))),LStatusOK)
#define LLayer_GetCurrent(f) (mockLayers+1)
#define LLayer_GetList(f) mockLayers
#define LLayer_GetNext(l) ((l)==mockLayers?mockLayers+1:NULL)
#define LLayer_GetLayerNumber(l) ((l)->number)
#define LLayer_GetPurposeNumber(l) 0
#define LLayer_GetName(l,b,n) strcpy(b,"layer")
#define LDialog_PickList(t,o,n,d) (defaultLayer=(d),pick)
#define LDialog_AlertBox(x) ((void)0)
union _LObject { struct { LLayer layer; LInstance inst; LRect box; }; };
#define LObject_GetLayer(c,o) ((o)->layer)
#define LObject_GetShape(o) ((o)->inst?LObjInstance:LBox)
#define LObject_GetInstance(o) ((o)->inst)
#define LObject_GetMbb(o) ((o)->box)
#define LInstance_GetMbb(i) (obj->box)
static union _LObject copyObj;
#define LObject_Copy(c,l,o) (written=(l)->number,&copyObj)
#define LObject_Transform_Ex99(o,t) (shapeTransform=(t))
LCoord LFile_MicronsToIntU(LFile f, double v) { return (LCoord)llround(v * 1000.0); }
double LFile_IntUtoMicrons(LFile f, LCoord v) { return (double)v / 1000.0; }
LTransform_Ex99 LTransform_Set_Ex99(LCoord x,LCoord y,LOrientation_Ex99 a,LMagnification m)
{
    LTransform_Ex99 t = {0}; t.translation=LPoint_Set(x,y); t.orientation=a; t.magnification=m; return t;
}
#include "Ledit_OutputLayer.h"
"""
code += block("Ledit_BatchCellBias.h", "#define BATCH_BIAS_MAX_CELLS", "static LCell BatchPickSourceCell")
code += block("Ledit_Fillet.h", "#define ROUND_DEFAULT_TIERS", "double RoundedMinimumPointSpacing")
code += block("Ledit_ClearProperties.h", "static void ClearPropFormatBytes", "static int ClearPropIsShapeObject")
code += block("Ledit_Scale.h", "static int ScaleLayoutItem", "static void ScaleLayoutSelection")
code += r"""
int main(void)
{
    DPoint concave[]={{0,0},{4,0},{4,1},{1,1},{1,4},{0,4}}, reversed[6], centroid;
    double shapeArea;
    assert(ShapeMoments(concave,6,&centroid,&shapeArea) && shapeArea==7);
    assert(fabs(centroid.x-19.0/14)<1e-9 && centroid.x==centroid.y);
    DPoint combined=OutlinePoint(0,0);
    double total=0;
    AddAreaCenter(&combined,&total,centroid,shapeArea);
    AddAreaCenter(&combined,&total,OutlinePoint(10,20),1);
    assert(total==8 && combined.x==19.5/8 && combined.y==29.5/8);
    for(int j=0;j<6;j++) reversed[j]=OutlinePoint(4e8+concave[5-j].x,-4e8+concave[5-j].y);
    assert(ShapeMoments(reversed,6,&centroid,&shapeArea) && shapeArea==7);
    assert(fabs(centroid.x-4e8-19.0/14)<1e-6);
    DPoint line[]={{-2,2},{0,2},{5,2}};
    assert(!ShapeMoments(line,3,&centroid,&shapeArea));
    assert(CircleGroupCenter(line,3).x==1);
    CellNode nodes[6]={0};
    const char *names[]={"5_Base","aKm_Part","MidBlock","loGo","Top","Wafer"};
    for(int i=0;i<6;i++){
        strcpy(cells[i].name,names[i]);
        nodes[i].cell=cells+i;
        strcpy(nodes[i].name,names[i]);
    }
    CellLink links[]={{4,0},{4,1},{1,0},{1,0},{3,2},{2,0},{4,3},{5,4},{0,5}};
    CellGraph g={nodes,links,6,8};
    assert(ComputeCellDepths(&g));
    assert(nodes[0].depth==0 && nodes[4].depth==3 && nodes[5].depth==4);
    assert(TraceCellParents(&g,0)==5 && nodes[1].direct==2 && nodes[5].distance==2);
    assert(ExcludedDepthName("GRID") && ExcludedDepthName("aKm_Part") && ExcludedDepthName("loGo"));
    assert(PlanDepthNamesEx(NULL,&g,1)==3);
    assert(!strcmp(nodes[0].target,"0_Base") && !strcmp(nodes[4].target,"3_Top") && !strcmp(nodes[5].target,"4_Wafer"));
    assert(!nodes[1].changed && !nodes[2].changed && !nodes[3].changed);
    strcpy(nodes[0].name,"5Base");
    for(int i=0;i<6;i++) nodes[i].changed=0;
    assert(PlanDepthNamesEx(NULL,&g,1)==3 && !strcmp(nodes[0].target,"0Base"));
    strcpy(nodes[0].name,"0_Base");
    for(int i=0;i<6;i++) nodes[i].changed=0;
    assert(PlanDepthNamesEx(NULL,&g,1)==2 && !nodes[0].changed);
    strcpy(nodes[0].name,"5_Base");
    for(int i=0;i<6;i++) nodes[i].changed=0;
    assert(PlanDepthNames(NULL,&g)==3);
    assert(!strcmp(nodes[0].target,"0_5_Base"));
    failAt=&cells[4];
    assert(ApplyDepthNames(NULL,&g)==0);
    for(int i=0;i<6;i++) assert(!strcmp(cells[i].name,names[i]) && !cells[i].tagged);
    failAt=NULL;
    for(int i=0;i<6;i++) nodes[i].changed=0;
    assert(PlanDepthNames(NULL,&g)==3 && ApplyDepthNames(NULL,&g)==1);
    assert(!strcmp(cells[4].name,"3_Top") && !strcmp(cells[5].name,"4_Wafer"));
    for(int i=0;i<6;i++) { nodes[i].changed=0; strcpy(nodes[i].name,cells[i].name); }
    assert(PlanDepthNames(NULL,&g)==0);
    nodes[4].depth=2;
    assert(PlanDepthNames(NULL,&g)==1 && !strcmp(nodes[4].target,"2_Top"));
    strcpy(cells[2].name,"2_Top");
    assert(PlanDepthNames(NULL,&g)==-1);
    g.edges++;
    assert(!ComputeCellDepths(&g));

    LayoutHit h={0};
    DPoint a=OutlinePoint(0,0), b=OutlinePoint(80,0);
    assert(MeasureKink(a,b,OutlinePoint(80,8),10,5,&h) && h.metric==8 && h.degrees==90);
    assert(MeasureKink(a,b,OutlinePoint(80,-8),10,5,&h) && h.degrees==-90);
    assert(!MeasureKink(a,b,OutlinePoint(80,100),10,5,&h));
    assert(!MeasureKink(a,b,OutlinePoint(85,0),10,5,&h));
    assert(MeasureKink(a,b,OutlinePoint(160,10),10,5,&h));
    LayoutHit hits[3]={{0}};
    hits[0].metric=3; hits[1].metric=.00001; hits[2].metric=1;
    qsort(hits,3,sizeof(*hits),CompareLayoutHits);
    assert(hits[0].metric==.00001);

    union _LObject obj={0};
    obj.box.x0=100; obj.box.x1=300; obj.box.y0=20; obj.box.y1=80;
    OutputLayerChoice choice;
    pick=0;
    assert(ChooseLayerWithDefault(cells,1,1,&choice) && defaultLayer==0 && choice.useSourceLayer);
    for(int i=0;i<2;i++){
        obj.layer=mockLayers+i;
        assert(ScaleLayoutItem(cells,&obj,&choice,1,LPoint_Set(0,0),2));
        assert(written==i+1 && shapeTransform.translation.x==-200 && shapeTransform.translation.y==-50);
    }
    pick=1;
    assert(ChooseLayerWithDefault(cells,1,1,&choice));
    assert(ScaleLayoutItem(cells,&obj,&choice,0,LPoint_Set(10,0),.5));
    assert(written==1 && shapeTransform.magnification.denom==2 && shapeTransform.translation.x==5);
    struct _LInstance inst={0};
    inst.t.translation=LPoint_Set(10,20);
    inst.t.magnification.num=3; inst.t.magnification.denom=2;
    inst.repeat=LPoint_Set(1,1); inst.delta=LPoint_Set(50,0);
    obj.inst=&inst;
    assert(ScaleLayoutItem(cells,&obj,&choice,0,LPoint_Set(0,0),2));
    assert(captured.translation.x==20 && captured.magnification.num==3 && capturedDelta.x==100);
    assert(CopyPlacedInstance(cells,&inst,0,0,M_PI/2,1));
    assert(captured.translation.x==-20 && captured.translation.y==10 && captured.orientation==90);
    assert(CopyPlacedInstance(cells,&inst,0,0,0,2));
    assert(captured.translation.y==-20 && captured.orientation==-360);
    inst.repeat.x=3;
    assert(!CopyPlacedInstance(cells,&inst,0,0,M_PI/2,1));
    assert(CopyPlacedInstance(cells,&inst,30,40,0,0) && captured.translation.y==60);

    char tpl[64]="", err[128]="";
    BatchSuggestTemplate("0_Flap_Slit_0.5",tpl,sizeof(tpl));
    assert(!strcmp(tpl,"0_Flap_Slit_XX"));
    BatchSuggestTemplate("FlapSlit",tpl,sizeof(tpl));
    assert(!strcmp(tpl,"FlapSlit_XX"));
    strcpy(cells[0].name,"0_Flap_Slit_0.5");
    strcpy(cells[1].name,"0_Flap_Slit_2.0");
    BatchBiasPlan plan={0};
    assert(BatchBuildPlan(NULL,"0_Flap_Slit_0.5","0_Flap_Slit_XX","0","1.5","0.5","0.5","2.0","0.5",&plan,err,sizeof(err)));
    assert(plan.count==4 && plan.skipSourceCount==1 && plan.skipExistsCount==1 && plan.createCount==2);
    assert(plan.items[0].status==BatchStatusSkipSource && !strcmp(plan.items[0].name,"0_Flap_Slit_0.5") && plan.items[0].biasDbu==0);
    assert(plan.items[1].status==BatchStatusCreate && !strcmp(plan.items[1].name,"0_Flap_Slit_1.0") && plan.items[1].biasDbu==500);
    assert(plan.items[2].status==BatchStatusCreate && !strcmp(plan.items[2].name,"0_Flap_Slit_1.5") && plan.items[2].biasDbu==1000);
    assert(plan.items[3].status==BatchStatusSkipExists && !strcmp(plan.items[3].name,"0_Flap_Slit_2.0"));
    FreeBatchBiasPlan(&plan);
    assert(BatchBuildPlan(NULL,"Src","0_Flap_Slit_XX","0","-0.75","-0.05","","","",&plan,err,sizeof(err)));
    assert(plan.count==16 && plan.items[0].biasDbu==0 && !strcmp(plan.items[0].name,"0_Flap_Slit_0.00"));
    assert(plan.items[15].biasDbu==-750 && !strcmp(plan.items[15].name,"0_Flap_Slit_-0.75"));
    FreeBatchBiasPlan(&plan);
    assert(!BatchBuildPlan(NULL,"Src","0_Flap_Slit_XX","0","0.75","0.05","0.5","2.0","0.5",&plan,err,sizeof(err)));

    double rv=0, tiers[10]={0};
    int tc=0;
    assert(RoundParsePositiveDouble("0.5",1000,&rv) && rv==0.5);
    assert(!RoundParsePositiveDouble("0",1000,&rv) && !RoundParsePositiveDouble("-1",1000,&rv) && !RoundParsePositiveDouble("",1000,&rv));
    assert(RoundParseTierCount("", &tc) && tc==5);
    assert(RoundParseTierCount("8", &tc) && tc==8);
    assert(!RoundParseTierCount("0", &tc) && !RoundParseTierCount("101", &tc) && !RoundParseTierCount("2.5", &tc));
    assert(BuildFilletRadiusTiers(500, 0, 500, 5, tiers, 10)==1 && tiers[0]==500);
    assert(BuildFilletRadiusTiers(1000, 1, 200, 5, tiers, 10)==5 &&
           tiers[0]==1000 && tiers[1]==800 && tiers[2]==600 && tiers[3]==400 && tiers[4]==200);
    assert(BuildFilletRadiusTiers(1000, 1, 200, 2, tiers, 10)==2 && tiers[0]==1000 && tiers[1]==200);
    assert(BuildFilletRadiusTiers(500, 1, 500, 5, tiers, 10)==1 && tiers[0]==500);

    char bytesBuf[32]="";
    ClearPropFormatBytes(512, bytesBuf, sizeof(bytesBuf));
    assert(!strcmp(bytesBuf, "512 B"));
    ClearPropFormatBytes(2048, bytesBuf, sizeof(bytesBuf));
    assert(!strcmp(bytesBuf, "2.0 KB"));
    ClearPropFormatBytes(1048576 * 3ULL / 2ULL, bytesBuf, sizeof(bytesBuf));
    assert(!strcmp(bytesBuf, "1.50 MB"));
    assert(ClearPropConfirmKeyword("CLEAR", "CLEAR") && ClearPropConfirmKeyword("  CLEAR  ", "CLEAR"));
    assert(!ClearPropConfirmKeyword("clear", "CLEAR") && !ClearPropConfirmKeyword("", "CLEAR") && !ClearPropConfirmKeyword("CLEAR2", "CLEAR"));

    puts("Hierarchy, rename rollback, inspection, layer, placement, batch bias, fillet tier and property clear checks passed.");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp, "checks.c").write_text(code)
    flags = (["/std:c11","/nologo","/wd4819","/I"] if msvc else
             ["-std=gnu11","-include","stdint.h","-o","checks.exe","-I"])
    subprocess.run(compiler+flags+[str(root),"checks.c"],
                   cwd=tmp, check=True)
    subprocess.run([str(Path(tmp, "checks.exe"))], cwd=tmp, check=True)
