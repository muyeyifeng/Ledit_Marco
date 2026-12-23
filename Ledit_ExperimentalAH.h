/* Experimental right-hand upper quadrant. All distances below are DBU.
   Only the scratch cell is used for booleans. Source cells stay read-only. */
#ifndef LEDIT_EXPERIMENTAL_AH_H
#define LEDIT_EXPERIMENTAL_AH_H

#include "Ledit_AHCutFillet.h"

typedef struct {
    LObject *v;
    int n, capacity;
} AHSet;

enum { AHInside, AHTop, AHSlope, AHSide, AHP2, AHGuides, AHReview, AHAssembly, AHWork, AHCount };

typedef struct {
    int i,j,part;
    LPoint center;
} AHAnchor;

typedef struct {
    LCell cells[AHCount];
    LObject ignoredGuide;
    LLayer guide, ah, p2;
    LPoint origin;
    DPoint offset[4];
    AHAnchor *helpers;
    int helperCount;
    double pitch, radius, corner, minimum, step, scale;
    int rows, width, diagonal, review, p2Review, fits[AHTierCount], recovered;
    LayoutOutline die, limit, exclusion;
    AHSet clip, outside, quarter, flap[3];
} AHBuild;

int AHAdd(AHSet *set, LObject object)
{
    if (!object) return 0;
    if (set->n == set->capacity) {
        int size = set->capacity ? 2 * set->capacity : 16;
        LObject *p = realloc(set->v, size * sizeof(*p));
        if (!p) return 0;
        set->v = p;
        set->capacity = size;
    }
    set->v[set->n++] = object;
    return 1;
}

/* Keep operands on the guide layer. The empty AH layer receives the result.
   Copy it back before the next operation. Never delete inputs in the API. */
int AHOperation(AHBuild *b, AHSet *a, LBooleanOperation op, LCoord amount, AHSet *mask)
{
    LCell work = b->cells[AHWork];
    AHSet result = {0};
    LObject o;
    int ok = 1;
    if (!a->n) return 1;
    if (mask && !mask->n) return op==LBoolOp_SUBTRACT;
    if (LObject_GetList(work,b->ah) ||
        LCell_BooleanOperation(work,op,amount,a->v,a->n,mask ? mask->v : NULL,
                               mask ? mask->n : 0,b->ah,LFALSE) != LStatusOK) return 0;
    while ((o = LObject_GetList(work,b->ah)) != NULL) {
        if (!AHAdd(&result,LObject_Copy(work,b->guide,o)) || LObject_Delete(work,o) != LStatusOK) {
            ok = 0;
            break;
        }
    }
    free(a->v);
    *a = result;
    return ok;
}

int AHCollect(AHBuild *b, LCell source, LLayer layer, AHSet *set, LTransform_Ex99 *path, int depth)
{
    LObject o;
    LInstance inst;
    if (!source || depth>=32 || source==b->cells[AHWork]) return 0;
    for (o=LObject_GetList(source,layer);o;o=LObject_GetNext(o)) {
        if (o==b->ignoredGuide) continue;
        if (!depth) {
            if (!AHAdd(set,LObject_Copy(b->cells[AHWork],b->guide,o))) return 0;
        } else {
            LayoutOutline s={0};
            int i,k,ok=ReadLayoutOutline(o,&s,0,0.5,0);
            CloseLayoutOutline(&s);
            for (i=0;i<s.count;i++) {
                LPoint p=LPoint_Set(round(s.points[i].x),round(s.points[i].y));
                for (k=depth-1;k>=0;k--) p=LPoint_Transform_Ex99(p,path[k]);
                s.points[i]=OutlinePoint(p.x,p.y);
            }
            ok=ok && s.count>=3 && AHAdd(set,WriteRoundedOutline(b->cells[AHWork],b->guide,&s));
            FreeLayoutOutline(&s);
            if (!ok) return 0;
        }
    }
    for (inst=LInstance_GetList(source);inst;inst=LInstance_GetNext(inst)) {
        LPoint count=LInstance_GetRepeatCount(inst), delta=LInstance_GetDelta(inst);
        int i,j;
        for (i=0;i<count.x;i++) for (j=0;j<count.y;j++) {
            path[depth]=LInstance_GetTransform_Ex99(inst);
            path[depth].translation.x+=i*delta.x;
            path[depth].translation.y+=j*delta.y;
            if (!AHCollect(b,LInstance_GetCell(inst),layer,set,path,depth+1)) return 0;
        }
    }
    return 1;
}

int AHReadMask(AHBuild *b, LCell source, LLayer layer, AHSet *set)
{
    LTransform_Ex99 path[32];
    return AHCollect(b,source,layer,set,path,0) && set->n && AHOperation(b,set,LBoolOp_OR,0,NULL) && set->n;
}

int AHContour(AHSet *set, LayoutOutline *shape)
{
    if (set->n != 1 || !ReadLayoutOutline(set->v[0],shape,0,0.5,0)) return 0;
    CloseLayoutOutline(shape);
    return shape->count >= 3 && OutlineArea(shape) > 0;
}

/* Positive inside, negative outside. A center outside by less than the
   construction radius still contributes to the edge array. */
double AHClearance(LayoutOutline *shape, double x, double y)
{
    int i, j, inside = 0;
    double best = HUGE_VAL;
    for (i=0,j=shape->count-1; i<shape->count; j=i++) {
        DPoint a=shape->points[j], c=shape->points[i];
        double dx=c.x-a.x, dy=c.y-a.y, d=dx*dx+dy*dy;
        if (d == 0) continue;
        double t=fmax(0,fmin(1,((x-a.x)*dx+(y-a.y)*dy)/d));
        double u=x-a.x-t*dx, v=y-a.y-t*dy;
        best=fmin(best,u*u+v*v);
        if ((a.y>y)!=(c.y>y) && x<a.x+(y-a.y)*dx/dy) inside=!inside;
    }
    return inside ? sqrt(best) : -sqrt(best);
}

LPoint AHSite(AHBuild *b, int i, int j)
{
    return LPoint_Set(b->origin.x + (long)round(i*b->pitch/2),
                      b->origin.y + (long)round(j*b->pitch*sqrt(3.0)/2));
}

int AHEnd(AHBuild *b, int j)
{
    j=abs(j);
    return (int)fmin(b->width-(j%2),b->diagonal-j);
}

/* Half-pitch indices have the same parity as their row. Choose the largest
   vertical cap compatible with all rows below the diagonal transition.
   For each cap the diagonal intercept is limited by every narrower row. */
int AHProfile(AHBuild *b, int nx, int ny)
{
    int *ends=malloc((ny+1)*sizeof(int));
    int j,i,w,best=0;
    if (!ends) return 0;
    for (j=0;j<=ny;j++) {
        for (i=nx-((nx-j)&1);i>=0;i-=2) {
            LPoint p=AHSite(b,i,j);
            double x=b->origin.x+(p.x-b->origin.x)/b->scale;
            double y=b->origin.y+(p.y-b->origin.y)/b->scale;
            if (AHClearance(&b->die,x,y)*b->scale>=b->radius) break;
        }
        if (i<0) break;
        ends[j]=i;
    }
    /* A short last row must not force the entire vertical edge inward.
       Score all heights. Beyond row k-w the lost half-pitches occur in
       pairs (0,2,2,4,4,...), whose sum is floor(m*m/2). */
    int last=j-1;
    if (last>=3) for (w=4;w<=ends[0];w+=2) {
        int limit=INT_MAX;
        for (j=0;j<=last;j++) {
            if (ends[j]<w-j%2 && ends[j]+j<limit) limit=ends[j]+j;
            int k=(int)fmin(limit,w+j-1);
            k-=k%2;
            if (j<3 || k-w<1 || k-j<2) continue;
            int m=j-(k-w);
            int score=(j+1)*(w+1)-(j+1)/2-(m/2)*(m-m/2)*2;
            if (score>best) {
                best=score;
                b->rows=j;
                b->width=w;
                b->diagonal=k;
            }
        }
    }
    free(ends);
    return best>0;
}

/* Each bridge is the center of a helper in Draw_Regular_Boundary.
   Index its outward equilateral vertex (the vertical edge spans two rows).
   Keep the exact first row and extend each face from its own lattice origin. */
int AHAnchors(AHBuild *b, DPoint *edge, BoundaryBridge *bridges, int n)
{
    int index, found[4]={0};
    double h=b->pitch*sqrt(3.0)/2;
    b->helpers=malloc(n*sizeof(*b->helpers));
    if (!b->helpers) return 0;
    for (index=0;index<n;index++) {
        DPoint a=edge[index], z=edge[(index+1)%n], q=bridges[index].center;
        if (q.x<b->origin.x-0.5 || q.y<b->origin.y-0.5) continue;
        int i=(int)round((a.x-b->origin.x)*2/b->pitch);
        int j=(int)round((a.y-b->origin.y)/h);
        int k;
        if (a.y==z.y && a.x>z.x) {
            k=AHTop;
            i--;
            j++;
        } else if (a.x==z.x && a.y<z.y) {
            k=AHSide;
            i++;
            j++;
        } else if (a.x>z.x && a.y<z.y) {
            k=AHSlope;
            i++;
            j++;
        } else continue;
        AHAnchor *anchor=&b->helpers[b->helperCount++];
        anchor->i=i;
        anchor->j=j;
        anchor->part=k;
        anchor->center=LPoint_Set(round(q.x),round(q.y));
        if (!found[k]) {
            b->offset[k]=OutlinePoint(q.x-b->origin.x-i*b->pitch/2,
                                      q.y-b->origin.y-j*h);
            if (k==AHTop) b->offset[k].x=0;
            if (k==AHSide) b->offset[k].y=0;
            found[k]=1;
        }
    }
    return found[AHTop] && found[AHSide] && found[AHSlope];
}

int AHBoundary(AHBuild *b, AHSet *p2, double inner, double outer)
{
    int n=0,j,i,cap=4*b->rows+2*b->width+8;
    DPoint *edge=malloc(cap*sizeof(*edge));
    BoundaryBridge *bridges=malloc(cap*sizeof(*bridges));
    LayoutOutline shape={0};
    int ok=0;
    if (edge && bridges) {
        int side;
        for (side=1;side>=-1;side-=2) {
            for (j=-b->rows;j<b->rows;j++) {
                LPoint p=AHSite(b,side*AHEnd(b,j),side*j);
                edge[n++]=OutlinePoint(p.x,p.y);
            }
            for (i=AHEnd(b,b->rows);i>-AHEnd(b,b->rows);i-=2) {
                LPoint p=AHSite(b,side*i,side*b->rows);
                edge[n++]=OutlinePoint(p.x,p.y);
            }
        }
        int used=BuildRegularContour(edge,n,b->radius+inner,b->radius+outer,
                                     b->corner+inner,b->corner+outer,b->pitch,b->step,bridges,&shape);
        if (used && AHAnchors(b,edge,bridges,used))
            ok=AHAdd(p2,WriteRoundedOutline(b->cells[AHWork],b->guide,&shape));
    }
    free(edge);
    free(bridges);
    FreeLayoutOutline(&shape);
    return ok;
}

/* The helper circle is the incircle, matching the apothem used by P2. */
LObject AHHex(AHBuild *b, LPoint p)
{
    LayoutOutline shape={0};
    int i,j,segments=(int)ceil(M_PI/3*sqrt(b->corner/4));
    LObject o=NULL;
    if (segments<2) segments=2;
    for (i=0;i<6;i++) {
        DPoint c=OutlineArcPoint(OutlinePoint(p.x,p.y),2*(b->radius-b->corner)/sqrt(3.0),
                                 (i+0.5)*M_PI/3);
        for (j=0;j<=segments;j++)
            if (!OutlineAppend(&shape,OutlineArcPoint(c,b->corner,(i+(double)j/segments)*M_PI/3)))
                goto done;
    }
    CloseLayoutOutline(&shape);
    for (i=0;i<shape.count;i++) {
        shape.points[i].x=round(shape.points[i].x);
        shape.points[i].y=round(shape.points[i].y);
    }
    o=WriteRoundedOutline(b->cells[AHWork],b->guide,&shape);
done:
    FreeLayoutOutline(&shape);
    return o;
}

int AHClone(AHSet *to, AHSet *from)
{
    int i;
    for (i=0;i<from->n;i++) if (!AHAdd(to,from->v[i])) return 0;
    return 1;
}

int AHNear(AHSet *mask, LRect box)
{
    int i;
    for (i=0;i<mask->n;i++) {
        LRect r=LObject_GetMbb(mask->v[i]);
        if (box.x0<r.x1 && box.x1>r.x0 && box.y0<r.y1 && box.y1>r.y0) return 1;
    }
    return 0;
}

int AHFilletFragment(AHBuild *b, int part, AHSet *flap, LObject *object)
{
    LayoutOutline input={0},output={0};
    LayoutOutline *masks=flap->n ? calloc(flap->n,sizeof(*masks)) : NULL;
    int i,count=0,status=-1;
    double radii[AHTierCount];
    AHFilletRadii(b->corner,b->minimum,radii);
    LRect box=LObject_GetMbb(*object);
    if (flap->n && !masks) return -1;
    if (!ReadLayoutOutline(*object,&input,0,0.5,0)) goto done;
    CloseLayoutOutline(&input);
    if (input.count<3) { status=0; goto done; }
    for (i=0;i<flap->n;i++) {
        LRect r=LObject_GetMbb(flap->v[i]);
        if (box.x0>r.x1 || box.x1<r.x0 || box.y0>r.y1 || box.y1<r.y0) continue;
        LayoutOutline *mask=&masks[count++];
        if (!ReadLayoutOutline(flap->v[i],mask,0,0.5,0)) goto done;
        CloseLayoutOutline(mask);
    }
    status=AHLocalFillets(&input,part==AHP2 || part==AHInside ? NULL : &b->limit,
                          masks,count,radii,b->step,&output,b->fits);
    if (!status) {
        status=AHRecoverFillets(&input,radii,b->step,&output,b->fits);
        if (status==1) b->recovered++;
    }
    if (status==1) {
        *object=WriteRoundedOutline(b->cells[AHWork],b->guide,&output);
        if (!*object) status=-1;
    }
done:
    for (i=0;i<count;i++) FreeLayoutOutline(&masks[i]);
    free(masks);
    FreeLayoutOutline(&input);
    FreeLayoutOutline(&output);
    return status;
}

int AHFinish(AHBuild *b, int part, AHSet *cut, AHSet *plain, AHSet *flap)
{
    int i;
    double fullArea=part!=AHP2 && cut->n ? fabs(LObject_Area(cut->v[0])) : 0;
    /* The bridge positions provide P2 clearance. Only DRIE and Flap
       are cutting masks for AH, never the P2 offset or symmetry axes. */
    if (part!=AHP2 && part!=AHInside &&
        !AHOperation(b,cut,LBoolOp_AND,0,&b->clip)) return 0;
    int intersects=0;
    for (i=0;i<cut->n;i++)
        if (AHNear(flap,LObject_GetMbb(cut->v[i]))) intersects=1;
    /* The P2 bounding box also covers the space outside its diagonal.
       Do not refit thousands of tangent segments for a disjoint Flap. */
    if (part==AHP2 && intersects) {
        AHSet overlap={0};
        int ok=AHClone(&overlap,cut) && AHOperation(b,&overlap,LBoolOp_AND,0,flap);
        intersects=overlap.n>0;
        free(overlap.v);
        if (!ok) return 0;
    }
    if (intersects && !AHOperation(b,cut,LBoolOp_SUBTRACT,0,flap)) return 0;
    for (i=0;i<cut->n;i++) {
        LObject o=cut->v[i];
        /* Bounding-box candidates include intact hexagons. A boolean cut
           can only reduce the area of a disjoint array member. */
        if (part==AHP2 ? intersects : fullArea<=0 || fabs(LObject_Area(o))<fullArea) {
            int fit=AHFilletFragment(b,part,flap,&o);
            if (fit<0) return 0;
            if (!fit) {
                if (part!=AHP2) {
                    if (!LObject_Copy(b->cells[AHReview],b->guide,o)) return 0;
                    b->review++;
                    continue;
                }
                b->p2Review++;
            }
        }
        if (!AHAdd(plain,o)) return 0;
    }
    if (part==AHP2 && !AHOperation(b,plain,LBoolOp_AND,0,&b->quarter)) return 0;
    for (i=0;i<plain->n;i++)
        if (!LObject_Copy(b->cells[part],part==AHP2 ? b->p2 : b->ah,plain->v[i])) return 0;
    return plain->n || part!=AHP2;
}

int AHArrays(AHBuild *b, int nx, int ny)
{
    AHSet cut[4]={{0}},plain[4]={{0}};
    int i,j,k,ok=0;
    for (j=0;j<=ny;j++) for (i=j%2;i<=nx;i+=2) {
        LPoint p=AHSite(b,i,j);
        int nearEdge=0;
        k=AHInside;
        if (j>b->rows || i>AHEnd(b,j)) {
            /* Assign an entire site to its nearest side, without duplicating
               seam holes in adjacent cells. Compare normal projections. */
            double top=(j-b->rows)*sqrt(3.0), side=i-b->width;
            double slope=(i+j-b->diagonal)*sqrt(3.0)/2;
            k=top>=slope && top>=side ? AHTop : side>=slope ? AHSide : AHSlope;
            p=LPoint_Set(b->origin.x+round(i*b->pitch/2+b->offset[k].x),
                         b->origin.y+round(j*b->pitch*sqrt(3.0)/2+b->offset[k].y));
            /* The two endpoints of each bridge were snapped independently.
               Retain that rounding instead of accumulating row errors. */
            int m;
            if (j==b->rows+1 || i==b->width+1 || i+j==b->diagonal+2)
            for (m=0;m<b->helperCount;m++) {
                AHAnchor *anchor=&b->helpers[m];
                if (anchor->i==i && anchor->j==j) {
                    p=anchor->center;
                    k=anchor->part;
                    break;
                }
            }
            double d=AHClearance(&b->limit,p.x,p.y);
            if (d < -b->radius) continue;
            nearEdge=d<1.16*b->radius+2;
        }
        if (!LCircle_New(b->cells[AHGuides],b->guide,p,(long)b->radius)) goto done;
        LObject hex=AHHex(b,p);
        if (!hex) goto done;
        if (AHNear(&b->flap[k==AHInside ? 1 : 2],LObject_GetMbb(hex))) nearEdge=1;
        if (!AHAdd(nearEdge ? &cut[k] : &plain[k],hex)) goto done;
    }
    for (k=0;k<4;k++)
        if (!AHFinish(b,k,&cut[k],&plain[k],&b->flap[k==AHInside ? 1 : 2])) goto done;
    ok=1;
done:
    for (k=0;k<4;k++) {
        free(cut[k].v);
        free(plain[k].v);
    }
    return ok;
}

int AHRun(AHBuild *b, LCell drie, LLayer layer, LCell flap, LCoord inset, LCoord gap,
          LCoord inner, LCoord outer, const char **error)
{
    AHSet p2={0},ready={0};
    int ok=0;
    *error="Need one connected DRIE contour on GDS 118/0.";
    if (!AHReadMask(b,drie,layer,&b->clip) || !AHContour(&b->clip,&b->die)) goto done;
    LRect r=LObject_GetMbb(b->clip.v[0]);
    *error="Symmetry center must be inside the inset DRIE.";
    if (AHClearance(&b->die,b->origin.x,b->origin.y)<=inset) goto done;
    double x=2.0*(r.x1-b->origin.x)/b->pitch+2;
    double y=2.0*(r.y1-b->origin.y)/(sqrt(3.0)*b->pitch)+2;
    *error="Grid too large (over 100000 candidate sites).";
    if (x*y>200000) goto done;
    int nx=(int)ceil(x),ny=(int)ceil(y);
    *error="Invalid DRIE inset or disconnected inset region.";
    if ((inset && !AHOperation(b,&b->clip,LBoolOp_SHRINK,inset,NULL)) ||
        !AHContour(&b->clip,&b->limit) ||
        !AHAdd(&b->quarter,LBox_New(b->cells[AHWork],b->guide,b->origin.x,b->origin.y,r.x1,r.y1))) goto done;
    *error="Cannot fit the three edges or P2 bridges. Check scale, pitch, gap and radius.";
    if (!AHProfile(b,nx,ny) || !AHBoundary(b,&p2,inner,outer) ||
        !AHClone(&b->outside,&p2) || !AHOperation(b,&b->outside,LBoolOp_GROW,outer,NULL) ||
        !AHContour(&b->outside,&b->exclusion)) goto done;
    *error="P2 plus outer clearance exceeds inset DRIE. Reduce scale or inset.";
    int i;
    for (i=0;i<b->exclusion.count;i++) {
        DPoint q=b->exclusion.points[i];
        if (AHClearance(&b->limit,q.x,q.y)<0) goto done;
    }
    if (flap) {
        *error="Cannot read or grow Flap GDS 50/0.";
        if (!AHReadMask(b,flap,b->ah,&b->flap[2]) ||
            !AHClone(&b->flap[0],&b->flap[2]) ||
            !AHOperation(b,&b->flap[0],LBoolOp_GROW,outer,NULL) || !b->flap[0].n ||
            !AHClone(&b->flap[1],&b->flap[0]) ||
            !AHOperation(b,&b->flap[1],LBoolOp_GROW,inner,NULL) || !b->flap[1].n ||
            !AHOperation(b,&b->flap[2],LBoolOp_GROW,gap,NULL) || !b->flap[2].n) goto done;
    }
    *error="P2 clipping or rounding failed.";
    if (!AHFinish(b,AHP2,&p2,&ready,&b->flap[0])) goto done;
    *error="AH generation failed. Check layer access, clipping and grid.";
    if (!AHArrays(b,nx,ny)) goto done;
    *error="Cannot assemble quadrant.";
    LMagnification mag={1,1};
    for (i=0;i<=AHP2;i++)
        if (!LInstance_New_Ex99(b->cells[AHAssembly],b->cells[i],LTransform_Set_Ex99(0,0,0,mag),
                                LPoint_Set(1,1),LPoint_Set(0,0))) goto done;
    ok=1;
done:
    free(p2.v);
    free(ready.v);
    return ok;
}

int AHCoordinate(LFile file, const char *value, LCoord *out)
{
    char *end;
    double x=strtod(value,&end);
    if (end==value || !isfinite(x) || fabs(x)>LFile_IntUtoMicrons(file,WORLD_MAX)) return 0;
    while (*end==' ' || *end=='\t') end++;
    if (*end) return 0;
    *out=LFile_MicronsToIntU(file,x);
    return 1;
}

void BuildAHQuarter(void)
{
    LCell current=LCell_GetVisible();
    if (!current) return;
    LFile file=LCell_GetFile(current);
    AHBuild b={0};
    LDialogItem fields[]={
        {"DRIE cell (118/0)","0_DRIE"},{"Flap cell (50/0), optional",""},
        {"Linear scale (%)","80"},{"Center pitch (um)","36.5"},{"Hole gap (um)","4.6"},
        {"Corner radius (um)","8"},{"Minimum corner radius (um)","1.85"},{"DRIE inset (um)","2.8"},
        {"Symmetry center X (um)","725"},{"Symmetry center Y (um)","725"}
    };
    if (!LDialog_MultiLineInputBox("Experimental upper right AH quarter",fields,10)) return;
    LCell drie=LCell_Find(file,fields[0].value);
    LCell flap=fields[1].value[0] ? LCell_Find(file,fields[1].value) : NULL;
    LLayer layer=LLayer_FindGDS(file,118,0);
    b.ah=LLayer_FindGDS(file,50,0);
    b.p2=LLayer_FindGDS(file,33,0);
    if (!drie || (fields[1].value[0] && !flap) || !layer || !b.ah || !b.p2) {
        LDialog_AlertBox("Missing input cell or GDS layer 118/0, 33/0 or 50/0.");
        return;
    }
    char *end;
    b.scale=strtod(fields[2].value,&end)/100;
    LCoord d[5];
    int i;
    for (i=0;i<5;i++) if (!ReadLayoutDistance(file,fields[i+3].value,&d[i])) break;
    b.step=RoundedMinimumPointSpacing(file);
    if (i!=5 || *end || !(b.scale>0 && b.scale<1) || d[1]<=0 || d[0]<=d[1] ||
        d[3]<=0 || d[3]>d[2] || d[2]<(b.step+2)*2 || d[2]>(d[0]-d[1])/2) {
        LDialog_AlertBox("Require 0 < scale < 100, pitch > gap > 0 and 0 < minimum <= corner <= (pitch-gap)/2. Check grid.");
        return;
    }
    if (!AHCoordinate(file,fields[8].value,&b.origin.x) || !AHCoordinate(file,fields[9].value,&b.origin.y)) {
        LDialog_AlertBox("Enter valid symmetry center X and Y in microns.");
        return;
    }
    b.pitch=d[0];
    b.radius=(d[0]-d[1])/2;
    b.corner=d[2];
    b.minimum=d[3];
    const char *names[]={"Inner","Top","Diagonal","Side","P2","Guides","Review","Quarter","Scratch"};
    char name[64],message[350];
    int run;
    for (run=1;run<=9999;run++) {
        for (i=0;i<AHCount;i++) {
            snprintf(name,sizeof(name),"XAH%d_%s",run,names[i]);
            if (LCell_Find(file,name)) break;
        }
        if (i==AHCount) break;
    }
    if (run>9999 || !(b.guide=CreateBoundaryHelperLayer(file))) {
        LDialog_AlertBox("Cannot allocate experiment name or guide layer.");
        return;
    }
    const char *error="Cannot create experiment cells.";
    for (i=0;i<AHCount;i++) {
        snprintf(name,sizeof(name),"XAH%d_%s",run,names[i]);
        b.cells[i]=LCell_New(file,name);
        if (!b.cells[i]) break;
    }
    int ok=i==AHCount && AHRun(&b,drie,layer,flap,d[4],d[1],
                              LFile_MicronsToIntU(file,3.9),LFile_MicronsToIntU(file,2.3),&error);
    int failed=0;
    for (i=AHWork;i>=(ok ? AHWork : 0);i--)
        if (b.cells[i] && LCell_Delete(b.cells[i])!=LStatusOK) failed++;
    free(b.clip.v);
    free(b.outside.v);
    free(b.quarter.v);
    free(b.helpers);
    for (i=0;i<3;i++) free(b.flap[i].v);
    FreeLayoutOutline(&b.die);
    FreeLayoutOutline(&b.limit);
    FreeLayoutOutline(&b.exclusion);
    if (ok) {
        snprintf(message,sizeof(message),
                 "XAH%d_Quarter and XAH%d_Guides. Mirror origin (um): %.6f, %.6f.\nFits by radius (max to min): %d / %d / %d / %d / %d. Recovered polygons: %d. AH moved to XAH%d_Review: %d. P2 unrounded: %d. Cleanup failures: %d.",
                 run,run,LFile_IntUtoMicrons(file,b.origin.x),LFile_IntUtoMicrons(file,b.origin.y),
                 b.fits[0],b.fits[1],b.fits[2],b.fits[3],b.fits[4],b.recovered,run,b.review,b.p2Review,failed);
    } else snprintf(message,sizeof(message),"XAH%d: %s Cleanup failures: %d.",run,error,failed);
    LDialog_AlertBox(message);
}
#endif
