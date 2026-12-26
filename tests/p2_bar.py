"""Exercise P2 BAR geometry. Check boolean operands with a mock UPI."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

def section(name, start, stop):
    text = (root / name).read_text()
    i = text.index(start)
    return text[i:text.index(stop, i)]

src = r"""
#define _USE_MATH_DEFINES
#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef NDEBUG
#include <assert.h>
#define WORLD_MAX INT_MAX
typedef struct { double x, y; } DPoint;
"""
src += section('Ledit_Outline.h','typedef struct','int ReadLayoutOutline')
src += section('Ledit_Outline.h','void FreeLayoutOutline','int ReadLayoutDistance')
src += section('Ledit_Fillet.h','#define ROUNDED_MAX_TURN','LObject WriteRoundedOutline')
src += section('Ledit_Fillet.h','void PreserveTessellatedFillets','#define FILLET_SOURCE_PROPERTY')
src += '#include "Ledit_AHCutFillet.h"\n'
src += section('Ledit_ExperimentalAH.h','double AHClearance','LPoint AHSite')
src += section('Ledit_P2Bar.h','typedef struct','/* Only adjusted')
src += r"""
typedef int AHBuild;
typedef LayoutOutline *LObject;
typedef struct {int n; LObject v[8];} AHSet;
typedef AHSet *LCell;
typedef int LLayer;
static AHSet exported;
int AHAdd(AHSet *set,LObject o) {assert(set->n<8);set->v[set->n++]=o;return 1;}
int ReadLayoutOutline(LObject o,LayoutOutline *s,int a,double b,int c) {
    for(int i=0;i<o->count;i++) assert(OutlineAppend(s,o->points[i]));
    return 1;
}
#define LCell_GetFile(cell) 1
LCell LCell_New(int file,const char *label) {
    assert(!strcmp(label,"XBAR7_AH_Modified")); return &exported;
}
LObject LObject_Copy(LCell cell,LLayer layer,LObject obj) {
    assert(layer==50);AHAdd(cell,obj);return obj;
}
enum {LBoolOp_GROW,LBoolOp_OR,LBoolOp_SUBTRACT,LBoolOp_SHRINK};
static int calls;
static AHSet inside={3},outside={2};
int AHOperation(AHBuild *b, AHSet *set,int op,long amount,AHSet *mask) {
    switch(calls++) {
        case 0: assert(set==&inside && set->n==3 && op==LBoolOp_GROW && amount==3912 && !mask); break;
        case 1: assert(set==&inside && set->n==3 && op==LBoolOp_OR && !mask); break;
        case 2: assert(set==&inside && op==LBoolOp_GROW && amount==4000); break;
        case 3: assert(set==&inside && op==LBoolOp_OR); break;
        case 4: assert(set==&inside && op==LBoolOp_SHRINK && amount==4000); break;
        case 5: assert(set==&outside && op==LBoolOp_GROW && amount==2304 && !mask); break;
        case 6: assert(set==&inside && op==LBoolOp_SUBTRACT && mask==&outside); break;
        default: assert(0);
    }
    return 1;
}
"""
src += section('Ledit_P2Bar.h','int BarMasks','#include "Ledit_P2Join.h"')
src += section('Ledit_P2Bar.h','int BarPartition(','int BarReadHoles(')
src += section('Ledit_P2Bar.h','int BarCopyHole(','int BarRun(')
src += section('Ledit_P2Join.h','enum { JoinMaxTips','/* UPI')
src += r"""
void point(LayoutOutline *s,double angle,double x,double y) {
    double u=round(x*cos(angle)-y*sin(angle))+725000;
    double v=round(x*sin(angle)+y*cos(angle))+725000;
    assert(OutlineAppend(s,OutlinePoint(u,v)));
}

void run(double angle,int irregular) {
    LayoutOutline frame={0},rounded={0};
    BarHole holes[3]={0};
    BarRules r={4600,3900,2300,4000,1850,1000};
    point(&frame,angle,0,-30000);
    point(&frame,angle,90000,-30000);
    point(&frame,angle,90000,30000);
    point(&frame,angle,0,30000);
    for(int i=0;i<3;i++) {
        double x=i==0 ? 12000 : i==1 ? 36610 : -12610;
        LayoutOutline *s=&holes[i].shape;
        point(s,angle,x-10000,-8000);
        point(s,angle,x+10000,-8000);
        point(s,angle,x+10000,8000);
        if(!i && irregular) {
            point(s,angle,x+3000,8000);
            point(s,angle,x,4000);
            point(s,angle,x-3000,8000);
        }
        point(s,angle,x-10000,8000);
        assert(BarMeasure(&holes[i]));
        holes[i].inside=AHClearance(&frame,holes[i].center.x,holes[i].center.y)>=0;
        assert(holes[i].inside==(i<2));
    }
    DPoint original=holes[0].center;
    assert(!BarCheck(&frame,holes,3,&r));
    assert(BarNeedsAdjustment(holes,3,0,&r));
    assert(!BarNeedsAdjustment(holes,3,1,&r));
    assert(!BarNeedsAdjustment(holes,3,2,&r));
    assert(BarShrink(&holes[0].shape,holes,&r)==1);
    original=holes[0].center;
    DPoint first=holes[0].shape.points[0];
    DPoint offsets[7];
    for(int i=0;i<holes[0].shape.count;i++)
        offsets[i]=OutlineSubtract(holes[0].shape.points[i],first);
    assert(BarAdjust(&frame,holes,3,0,&r)==1 && holes[0].changed);
    assert(holes[0].shape.count==(irregular ? 7 : 4));
    DPoint shift=OutlineSubtract(holes[0].center,original);
    assert(shift.x*cos(angle)+shift.y*sin(angle)>0);
    if(angle>0) assert(fabs(shift.x)>1 && fabs(shift.y)>1);
    for(int i=0;i<holes[0].shape.count;i++) {
        DPoint delta=OutlineSubtract(holes[0].shape.points[i],holes[0].shape.points[0]);
        assert(delta.x==offsets[i].x && delta.y==offsets[i].y);
    }
    assert(!holes[1].changed && !holes[2].changed);
    assert(r.moved==1 && !r.relaxed);
    assert(BarNeighbors(holes,holes,3,0,&r));
    assert(BarCheck(&frame,holes,3,&r));
    assert(BarFilletContour(&frame,holes,3,&r,10,&rounded));
    assert(r.fits[0]==4 && !r.recovered);
    assert(RollingFit(&rounded,4000,10+sqrt(2.)) && BarCheck(&rounded,holes,3,&r));
    for(int i=0;i<3;i++) FreeLayoutOutline(&holes[i].shape);
    FreeLayoutOutline(&frame);
    FreeLayoutOutline(&rounded);
}

void automatic(int gap,int width,int expected) {
    BarRules r={4600,3900,2300,4000,1850};
    BarHole h[4]={0};
    LayoutOutline frame={0},src[4]={0};
    int problem=0;
    point(&frame,0,0,-50000); point(&frame,0,60000,-50000);
    point(&frame,0,60000,50000); point(&frame,0,0,50000);
    for(int i=0;i<4;i++) {
        int y=i<2 ? -20000 : 20000;
        int left=i%2 ? 2000-gap-(i==3?600:0)-width : 2000;
        point(&src[i],0,left,y-8000); point(&src[i],0,left+width,y-8000);
        point(&src[i],0,left+width,y+8000); point(&src[i],0,left,y+8000);
        for(int j=0;j<4;j++) assert(OutlineAppend(&h[i].shape,src[i].points[j]));
        assert(BarMeasure(&h[i]));
        h[i].inside=!(i%2);
    }
    int ok=BarAutoFit(&frame,h,4,&r,&problem);
    assert(ok==(expected>=0));
    if(ok) {
        assert(r.shrink==expected);
        for(int i=0;i<4;i+=2) {
            assert(BarNeighbors(&h[i],h,4,i,&r));
            assert(h[i].hi.x-h[i].lo.x==width-2*expected);
            assert(!h[i+1].changed);
        }
    }
    for(int i=0;i<4;i++) { FreeLayoutOutline(&src[i]); FreeLayoutOutline(&h[i].shape); }
    FreeLayoutOutline(&frame);
}

/* A void encoded by a doubled bridge can straddle the vertex list seam,
   and branching T-junction bridges can chain multiple voids together. */
void voids(void) {
    DPoint p[]={{0,0},{100,0},{100,100},{50,100},{50,70},{70,70},
                {70,30},{30,30},{30,70},{50,70},{50,100},{0,100}};
    for(int dir=-1;dir<=1;dir+=2) for(int start=0;start<12;start++) {
        LayoutOutline s={0};
        for(int i=0;i<12;i++) assert(OutlineAppend(&s,p[(start+dir*i+12)%12]));
        assert(BarFillVoids(&s) && s.count==4 && OutlineArea(&s)==10000);
        FreeLayoutOutline(&s);
    }
    /* Nested T-junction void tree: main vertical bridge at x=50 branches right
       at y=70 to void1 (x=60..80, y=60..80) and continues down to void2
       (x=40..60, y=20..40), returning in one uninterrupted edge (50,40)->(50,100). */
    DPoint tree[]={
        {0,0},{100,0},{100,100},{50,100},
        {50,70},{60,70},{60,80},{80,80},{80,60},{60,60},{60,70},{50,70},
        {50,40},{60,40},{60,20},{40,20},{40,40},{50,40},
        {50,100},{0,100}
    };
    int nt = (int)(sizeof(tree)/sizeof(tree[0]));
    for(int dir=-1;dir<=1;dir+=2) for(int start=0;start<nt;start++) {
        LayoutOutline s={0};
        for(int i=0;i<nt;i++) assert(OutlineAppend(&s,tree[(start+dir*i+nt)%nt]));
        assert(BarFillVoids(&s) && RoundedOutlineIsSimple(&s) && fabs(OutlineArea(&s)-10000)<1e-6);
        FreeLayoutOutline(&s);
    }
}

void joint(int gap) {
    LayoutOutline bar={0},center={0},patch={0};
    DPoint tips[JoinMaxTips];
    point(&bar,0,-20000,-20000); point(&bar,0,20000,-20000);
    point(&bar,0,20000,1000);
    if(gap) {
        point(&bar,0,2000,1000); point(&bar,0,0,-500); point(&bar,0,-2000,1000);
    }
    point(&bar,0,-20000,1000);
    point(&center,0,-40000,0); point(&center,0,40000,0);
    point(&center,0,40000,20000); point(&center,0,-40000,20000);
    assert(!JoinCandidate(&center,&bar,tips));
    int n=JoinCandidate(&bar,&center,tips);
    LayoutOutline parts[JoinMaxPatches]={0};
    assert(JoinBuild(&bar,&center,tips,n,4000,parts)==2+gap);
    BarHole far={0};
    far.shape=bar;
    assert(BarMeasure(&far) && !JoinClear(&far,parts,2+gap,2300));
    for(int k=0;k<JoinMaxPatches;k++) FreeLayoutOutline(&parts[k]);
    assert(n==(gap?4:2));
    for(int i=0;i<2;i++) {
        LayoutOutline arc={0};
        assert(JoinShoulder(&bar,&center,tips[i?n-1:0],tips[i?0:n-1],4000,60,&arc));
        assert(arc.count>10 && RoundedOutlineIsSimple(&arc));
        FreeLayoutOutline(&arc);
    }
    if(gap) assert(JoinGap(&bar,&center,tips[1],tips[2],4000,60,&patch));
    FreeLayoutOutline(&patch); FreeLayoutOutline(&bar); FreeLayoutOutline(&center);
}

/* Scalloped BAR crossing center P2 at 6 points (two outer shoulders + two
   interior seam dips) must still build both outer shoulder fillets cleanly. */
void wavy_seam_six_crossings(void) {
    LayoutOutline bar={0}, center={0}, parts[JoinMaxPatches]={0};
    DPoint tips[JoinMaxTips];
    point(&bar,0,-22000,-20000); point(&bar,0,22000,-20000);
    point(&bar,0,22000,1200);
    point(&bar,0,10000,1200); point(&bar,0,8000,-400); point(&bar,0,6000,1200);
    point(&bar,0,-6000,1200); point(&bar,0,-8000,-400); point(&bar,0,-10000,1200);
    point(&bar,0,-22000,1200);
    point(&center,0,-45000,0); point(&center,0,45000,0);
    point(&center,0,45000,25000); point(&center,0,-45000,25000);
    int n = JoinCandidate(&bar, &center, tips);
    assert(n == 6);
    int built = JoinBuild(&bar, &center, tips, n, 4000, parts);
    assert(built == 4);
    for (int k = 0; k < built; k++) {
        assert(parts[k].count >= 4 && RoundedOutlineIsSimple(&parts[k]));
        FreeLayoutOutline(&parts[k]);
    }
    FreeLayoutOutline(&bar); FreeLayoutOutline(&center);
}

void placement_export(void) {
    LayoutOutline frame={0},holes[5]={0};
    AHSet raw={0},ends={0},sel={0},fixed={0},full={0};
    LCell modified=NULL;
    point(&frame,0,0,0);point(&frame,0,300,0);
    point(&frame,0,300,300);point(&frame,0,0,300);
    /* Three placements. Only the middle one has centroids inside. */
    int x[]={-100,-50,100,200,500};
    for(int i=0;i<5;i++) {
        point(holes+i,0,x[i]-10,50);point(holes+i,0,x[i]+10,50);
        point(holes+i,0,x[i]+10,70);point(holes+i,0,x[i]-10,70);
        AHAdd(&raw,holes+i);
        if(i==0 || i==3 || i==4) AHAdd(&ends,holes+i);
    }
    assert(BarPartition(&raw,&ends,&frame,&sel,&fixed));
    assert(sel.n==3 && fixed.n==2 && fixed.v[0]==holes && fixed.v[1]==holes+4);
    assert(BarCopyHole(&full,50,sel.v[0],0,7,&modified) && !modified);
    assert(BarCopyHole(&full,50,sel.v[1],1,7,&modified));
    assert(BarCopyHole(&full,50,sel.v[2],0,7,&modified));
    assert(full.n==3 && modified->n==1 && modified->v[0]==holes+2);
    FreeLayoutOutline(&frame);
    for(int i=0;i<5;i++) FreeLayoutOutline(holes+i);
}

/* The right-hand tangent is beyond a long narrow slot. A circle
   restricted to six radii around the intersection cannot reach it. */
void long_seam(void) {
    LayoutOutline bar={0},center={0},parts[JoinMaxPatches]={0};
    DPoint tips[JoinMaxTips];
    point(&bar,0,-20000,-20000); point(&bar,0,40000,-20000);
    point(&bar,0,40000,-400); point(&bar,0,2000,-400);
    point(&bar,0,0,1000); point(&bar,0,-20000,1000);
    point(&center,0,-50000,0); point(&center,0,60000,0);
    point(&center,0,60000,30000); point(&center,0,-50000,30000);
    int n=JoinCandidate(&bar,&center,tips);
    assert(n==2 && JoinBuild(&bar,&center,tips,n,4000,parts)==2);
    assert(AHClearance(parts,745000,724800)>0 || AHClearance(parts+1,745000,724800)>0);
    for(int i=0;i<2;i++) FreeLayoutOutline(&parts[i]);
    FreeLayoutOutline(&bar); FreeLayoutOutline(&center);
}

/* Two closely spaced concave corners with a short sliver between them cannot
   fit separate fillets at [1.85..4.0] um, so BarFilletContour must bridge them
   into one concave arc (including when vertex 0 sits between the two corners).
   An outside obstacle near one corner should downgrade only that corner. */
void compound_pocket(void) {
    DPoint pts[] = {
        {0, 0}, {40000, 0}, {40000, 40000}, {28000, 40000},
        {20300, 34000}, {19700, 34000}, {12000, 40000}, {0, 40000}
    };
    BarRules r = {4400, 3900, 2300, 4000, 1850, 0};
    BarHole holes[2] = {0};
    /* Inside hole well clear of the boundary */
    point(&holes[0].shape, 0, 10000 - 725000, 10000 - 725000);
    point(&holes[0].shape, 0, 30000 - 725000, 10000 - 725000);
    point(&holes[0].shape, 0, 30000 - 725000, 20000 - 725000);
    point(&holes[0].shape, 0, 10000 - 725000, 20000 - 725000);
    assert(BarMeasure(&holes[0]));
    holes[0].inside = 1;
    /* Outside hole clear of R=4.0 bridged arc */
    point(&holes[1].shape, 0, 18000 - 725000, 45000 - 725000);
    point(&holes[1].shape, 0, 22000 - 725000, 45000 - 725000);
    point(&holes[1].shape, 0, 22000 - 725000, 49000 - 725000);
    point(&holes[1].shape, 0, 18000 - 725000, 49000 - 725000);
    assert(BarMeasure(&holes[1]));
    holes[1].inside = 0;

    int shift;
    for (shift = 0; shift < 8; shift++) {
        LayoutOutline raw = {0}, rounded = {0};
        for (int i = 0; i < 8; i++)
            assert(OutlineAppend(&raw, pts[(i + shift) % 8]));
        assert(BarFilletContour(&raw, holes, 2, &r, 10, &rounded));
        assert(!r.recovered && r.fits[0] == 7);
        assert(ValidateRoundedOutline(&rounded, 10, 0) && BarCheck(&rounded, holes, 2, &r));
        FreeLayoutOutline(&raw);
        FreeLayoutOutline(&rounded);
    }

    /* Move outside hole closer into the pocket mouth so R=4.0 violates 2.3 um
       clearance, forcing only the bridged pocket corner to downgrade. */
    FreeLayoutOutline(&holes[1].shape);
    memset(&holes[1], 0, sizeof(holes[1]));
    point(&holes[1].shape, 0, 19900 - 725000, 37000 - 725000);
    point(&holes[1].shape, 0, 20100 - 725000, 37000 - 725000);
    point(&holes[1].shape, 0, 20100 - 725000, 39000 - 725000);
    point(&holes[1].shape, 0, 19900 - 725000, 39000 - 725000);
    assert(BarMeasure(&holes[1]));
    holes[1].inside = 0;
    LayoutOutline raw = {0}, rounded = {0};
    for (int i = 0; i < 8; i++) assert(OutlineAppend(&raw, pts[i]));
    assert(BarFilletContour(&raw, holes, 2, &r, 10, &rounded));
    assert(!r.recovered && r.fits[0] == 6 && (r.fits[1] + r.fits[2] + r.fits[3] + r.fits[4]) == 1);
    assert(ValidateRoundedOutline(&rounded, 10, 0) && BarCheck(&rounded, holes, 2, &r));
    FreeLayoutOutline(&raw);
    FreeLayoutOutline(&rounded);
    /* Also verify standalone outer-corner rounding without holes (Round_P2_BAR_Corners). */
    double radii[AHTierCount];
    AHFilletRadii(4000, 1850, radii);
    memset(&r.fits, 0, sizeof(r.fits));
    LayoutOutline raw0 = {0}, rounded0 = {0};
    for (int i = 0; i < 8; i++) assert(OutlineAppend(&raw0, pts[i]));
    assert(BarLocalFilletsEx(&raw0, NULL, 0, radii, &r, 10, M_PI/18, &rounded0) == 1);
    assert(r.fits[0] == 7 && ValidateRoundedOutline(&rounded0, 10, 0));
    FreeLayoutOutline(&raw0);
    FreeLayoutOutline(&rounded0);

    FreeLayoutOutline(&holes[0].shape);
    FreeLayoutOutline(&holes[1].shape);
}

/* Verify that a 3-column BAR distributes the middle column symmetrically
   between the left and right columns even when outside clearance is asymmetric. */
void uniform_columns(void) {
    BarRules r = {4400, 3900, 2300, 4000, 1850, 0};
    BarHole h[5] = {0};
    LayoutOutline frame = {0};
    /* Asymmetric guide: left edge closer to col 0 than right edge is to col 2 */
    point(&frame, 0, -23000, -15000); point(&frame, 0, 25000, -15000);
    point(&frame, 0, 25000, 15000); point(&frame, 0, -23000, 15000);
    /* 3 inside columns at x = -15800, 0, +15800 (width=11400, gap=4400) */
    /* Plus 2 outside columns at x = -31600 (tight) and x = +32800 (looser) */
    double xs[5] = {-15800, 0, 15800, -31600, 32800};
    for (int i = 0; i < 5; i++) {
        point(&h[i].shape, 0, xs[i] - 5700, -5700);
        point(&h[i].shape, 0, xs[i] + 5700, -5700);
        point(&h[i].shape, 0, xs[i] + 5700, 5700);
        point(&h[i].shape, 0, xs[i] - 5700, 5700);
        assert(BarMeasure(&h[i]));
        h[i].inside = i < 3;
    }
    int problem = 0;
    assert(BarAutoFit(&frame, h, 5, &r, &problem) == 1);
    double dLM = h[1].center.x - h[0].center.x;
    double dMR = h[2].center.x - h[1].center.x;
    assert(fabs(dLM - dMR) < 50.0);
    for (int i = 0; i < 3; i++) assert(BarNeighbors(&h[i], h, 5, i, &r));
    for (int i = 0; i < 5; i++) FreeLayoutOutline(&h[i].shape);
    FreeLayoutOutline(&frame);
}

int main(void) {
    uniform_columns();
    compound_pocket();
    placement_export();
    joint(0); joint(1); wavy_seam_six_crossings(); long_seam();
    voids();
    BarRules rules={4600,3900,2300,4000,1850,1000};
    AHBuild b={0};
    assert(BarMasks(&b,&inside,&outside,&rules) && calls==7);
    calls=0; outside.n=0;
    assert(BarMasks(&b,&inside,&outside,&rules) && calls==5);
    for(int i=0;i<2;i++) {
        run(0,i);
        run(M_PI/6,i);
        run(M_PI/4,i);
    }
    automatic(4600,20000,808);
    automatic(4800,20000,708);
    automatic(6216,20000,0);
    automatic(4600,1500,-1);
    puts("P2 BAR geometry checks passed");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp, 'bar.c')
    source.write_text(src)
    exe = str(source.with_suffix('.exe'))
    cc = os.environ.get('CC','cc')
    compiler = [cc,'cc'] if Path(cc).stem=='zig' else [cc]
    subprocess.run(compiler+['-std=gnu11','-O2','-I',str(root),str(source),'-lm','-o',exe],check=True)
    subprocess.run([exe],check=True)
