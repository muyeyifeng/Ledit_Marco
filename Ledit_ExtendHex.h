#ifndef LEDIT_EXTEND_HEX_H
#define LEDIT_EXTEND_HEX_H

/* A tessellated regular hexagon has six long flats separated by arcs.
   Replace only the picked flat and its two neighboring arcs. */
int ExtendHexSide(LayoutOutline *s,DPoint pick,double radius,double step,LayoutOutline *out)
{
    int edges[6]={0},n=s->count,i,j,side=0;
    double lens[6]={0},best=-HUGE_VAL,sign=RollingOrientation(s);
    if(n<12 || radius<=0) return 0;
    for(i=0;i<n;i++) {
        double length=OutlineDistance(s->points[i],s->points[(i+1)%n]);
        if(length<=lens[5]) continue;
        for(j=5;j>0 && length>lens[j-1];j--) {
            lens[j]=lens[j-1];
            edges[j]=edges[j-1];
        }
        lens[j]=length;edges[j]=i;
    }
    if(lens[5]<step || lens[0]>1.15*lens[5]) return 0;
    for(i=0;i<6;i++) for(j=i+1;j<6;j++) if(edges[i]>edges[j]) {
        int swap=edges[i];edges[i]=edges[j];edges[j]=swap;
    }
    /* Only the chosen side depends on the click. The new tip remains
       at the intersection of the two original supporting lines. */
    DPoint origin={0};
    for(i=0;i<6;i++) {
        int k=edges[i];
        origin.x+=(s->points[k].x+s->points[(k+1)%n].x)/12.0;
        origin.y+=(s->points[k].y+s->points[(k+1)%n].y)/12.0;
    }
    DPoint aim=OutlineSubtract(pick,origin);
    if(hypot(aim.x,aim.y)<1) return 0;
    for(i=0;i<6;i++) {
        int k=edges[i],next=edges[(i+1)%6];
        DPoint a=s->points[k],b=s->points[(k+1)%n];
        DPoint u=OutlineSubtract(b,a),v=OutlineSubtract(s->points[(next+1)%n],s->points[next]);
        double angle=atan2(OutlineCross(u,v),OutlineDot(u,v));
        if(fabs(sign*angle-M_PI/3)>0.025 || (next-k+n)%n<2) return 0;
        double d=-sign*OutlineCross(u,aim)/hypot(u.x,u.y);
        if(d>best) {best=d;side=i;}
    }
    int left=edges[(side+5)%6],right=edges[(side+1)%6];
    DPoint a=s->points[left],b=s->points[(left+1)%n];
    DPoint c=s->points[right],d=s->points[(right+1)%n];
    DPoint u=OutlineSubtract(b,a),v=OutlineSubtract(d,c),gap=OutlineSubtract(c,b);
    double det=OutlineCross(u,v);
    if(fabs(det)<1e-8) return 0;
    double t=OutlineCross(gap,v)/det;
    DPoint apex=OutlinePoint(b.x+t*u.x,b.y+t*u.y);
    double turn=atan2(det,OutlineDot(u,v)),trim=radius*tan(fabs(turn)/2);
    if(t<=0 || trim>OutlineDistance(apex,b) || trim>OutlineDistance(apex,c)) return 0;
    double angle=atan2(u.y,u.x);
    DPoint tangent=OutlineArcPoint(apex,-trim,angle);
    double start=angle-sign*M_PI/2;
    DPoint center=OutlineArcPoint(tangent,-radius,start);
    if(!OutlineAppendArc(out,center,radius,start,turn,SampledArcStep(radius,step+sqrt(2.0),turn),0,1)) return 0;
    for(i=(right+1)%n;;i=(i+1)%n) {
        if(!OutlineAppend(out,s->points[i])) return 0;
        if(i==left) break;
    }
    out->twiceArcArea=0;
    return ValidateRoundedOutline(out,step,0) && RollingOrientation(out)==sign &&
           OutlineArea(out)>OutlineArea(s);
}

void ExtendRoundedHexagon(void)
{
    LCell cell=LCell_GetVisible();
    LSelection selection=LSelection_GetList();
    if(!cell || !selection) {
        LDialog_AlertBox("Select one or more rounded hexagon polygons.");
        return;
    }
    LFile file=LCell_GetFile(cell);
    LDialogItem fields[]={{"New tip radius (um)","1.85"}};
    LCoord radius;
    if(!LDialog_MultiLineInputBox("Extend rounded hexagon",fields,1)) return;
    if(!ReadLayoutDistance(file,fields[0].value,&radius) || radius<1) {
        LDialog_AlertBox("Enter a positive tip radius.");
        return;
    }
    /* Replacing an object can invalidate the selection iterator. */
    int count=CountSelectedObjects(selection),i,changed=0;
    LObject *objects=calloc(count,sizeof(*objects));
    if(!objects) {
        LDialog_AlertBox("Cannot allocate the selection list.");
        return;
    }
    for(i=0;i<count;i++) {
        objects[i]=LSelection_GetObject(selection);
        selection=LSelection_GetNext(selection);
    }
    LPoint p=LCursor_GetPositionEx99(0,1,"Click once toward the desired extensions.");
    DPoint pick=OutlinePoint(p.x,p.y);
    double step=RoundedMinimumPointSpacing(file);
    for(i=0;i<count;i++) {
        LObject original=objects[i];
        if(!original || LObject_GetShape(original)!=LPolygon) continue;
        LLayer layer=LObject_GetLayer(cell,original);
        if(!layer || !MacroUndoWritableLayer(layer)) continue;
        LayoutOutline s={0},out={0};
        if(ReadLayoutOutline(original,&s,0,0.5,0)) {
            CloseLayoutOutline(&s);
            if(ExtendHexSide(&s,pick,radius,step,&out)) {
                LObject created=WriteRoundedOutline(cell,layer,&out);
                if(created) {
                    if(DeleteMacroObject(cell,original)==LStatusOK) changed++;
                    else LObject_Delete(cell,created);
                }
            }
        }
        FreeLayoutOutline(&s);
        FreeLayoutOutline(&out);
    }
    free(objects);
    if(changed) LDisplay_Refresh();
    if(changed<count)
        LDialog_AlertBox(LFormat("Extended %d, skipped %d. Check shape, layer, direction and radius.",
                                 changed,count-changed));
}
#endif
