/* Add material only at the junction of two overlapping P2 instances. */
#ifndef LEDIT_P2_JOIN_H
#define LEDIT_P2_JOIN_H

enum { JoinMaxTips = 32, JoinMaxPatches = 18 };

DPoint JoinShift(DPoint a,DPoint v,double t)
{
    return OutlinePoint(a.x+t*v.x,a.y+t*v.y);
}

/* Sort all boundary crossings along the longest chord. The two ends
   (tips[0] and tips[n-1]) are the outer shoulders; any interior pairs
   bound either overlaps or narrow enclosed gaps along a scalloped seam. */
int JoinCrossings(LayoutOutline *a,LayoutOutline *b,DPoint *tips)
{
    int i,j,k,n=0;
    for(i=0;i<a->count;i++) {
        DPoint p=a->points[i],q=a->points[(i+1)%a->count];
        DPoint v=OutlineSubtract(q,p);
        double x0=fmin(p.x,q.x),x1=fmax(p.x,q.x),y0=fmin(p.y,q.y),y1=fmax(p.y,q.y);
        for(j=0;j<b->count;j++) {
            DPoint c=b->points[j],d=b->points[(j+1)%b->count];
            if((c.x<x0 && d.x<x0)||(c.x>x1 && d.x>x1)||
               (c.y<y0 && d.y<y0)||(c.y>y1 && d.y>y1)) continue;
            DPoint w=OutlineSubtract(d,c),z=OutlineSubtract(c,p);
            double det=OutlineCross(v,w);
            if(!det) continue;
            double t=OutlineCross(z,w)/det,u=OutlineCross(z,v)/det;
            if(t<0 || t>1 || u<0 || u>1) continue;
            DPoint hit=JoinShift(p,v,t);
            for(k=0;k<n;k++) if(OutlineDistance(hit,tips[k])<1) break;
            if(k<n) continue;
            if(n>=JoinMaxTips) return 0;
            tips[n++]=hit;
        }
    }
    if(n<2 || (n%2)!=0) return 0;
    double longest=0;
    DPoint axis={0};
    for(i=0;i<n;i++) for(j=i+1;j<n;j++) {
        double d=OutlineDistance(tips[i],tips[j]);
        if(d>longest) {longest=d;axis=OutlineSubtract(tips[j],tips[i]);}
    }
    for(i=0;i<n;i++) for(j=i+1;j<n;j++)
        if(OutlineDot(tips[i],axis)>OutlineDot(tips[j],axis)) {
            DPoint tmp=tips[i];tips[i]=tips[j];tips[j]=tmp;
        }
    return n;
}

/* Hidden closing edges must remain buried in the original P2 material. */
int JoinBuried(LayoutOutline *a,LayoutOutline *b,DPoint p,DPoint q,double step)
{
    int i,n=1+(int)ceil(OutlineDistance(p,q)/step);
    for(i=0;i<=n;i++) {
        DPoint v=JoinShift(p,OutlineSubtract(q,p),(double)i/n);
        if(AHClearance(a,v.x,v.y)<-1 && AHClearance(b,v.x,v.y)<-1) return 0;
    }
    return 1;
}

/* A long narrow seam can put the tangent circle well beyond the
   intersection. Follow each exposed edge from the crossing to the mouth. */
int JoinEdge(LayoutOutline *s,DPoint p)
{
    int i,best=0;
    double distance=HUGE_VAL;
    for(i=0;i<s->count;i++) {
        DPoint q=RollingNearest(p,s->points[i],s->points[(i+1)%s->count]);
        double d=OutlineDistance(p,q);
        if(d<distance) { best=i; distance=d; }
    }
    return best;
}

int JoinWalk(LayoutOutline *a,LayoutOutline *b,DPoint tip,int edge,int dir,
             double r,double reach,DPoint *seed)
{
    int n=a->count,i;
    double sign=RollingOrientation(a)*dir,walk=0,next=r/4;
    DPoint start=tip;
    for(i=0;i<n && walk<reach;i++) {
        DPoint end=a->points[(edge+(dir>0))%n],v=OutlineSubtract(end,start);
        double len=hypot(v.x,v.y);
        if(len>0) {
            while(next<=walk+len && next<=reach) {
                DPoint pos=JoinShift(start,v,(next-walk)/len);
                DPoint c=OutlinePoint(pos.x+sign*r*v.y/len,pos.y-sign*r*v.x/len);
                if(AHClearance(b,c.x,c.y)<=-r) { *seed=c; return 1; }
                next+=r/3;
            }
            walk+=len;
        }
        start=end;
        edge=(edge+n+dir)%n;
    }
    return 0;
}

/* Trace the two existing boundaries back to the intersection. Offset
   intermediate vertices slightly into their own material for overlap. */
int JoinTrace(LayoutOutline *a,DPoint tip,DPoint contact,int edge,int dir,
              double reach,LayoutOutline *chain)
{
    int n=a->count,i;
    double sign=RollingOrientation(a)*dir,walk=0;
    DPoint start=tip;
    for(i=0;i<n && walk<reach;i++) {
        DPoint end=a->points[(edge+(dir>0))%n];
        if(OutlineDistance(contact,RollingNearest(contact,start,end))<0.1) return 1;
        DPoint v=OutlineSubtract(end,start);
        double len=hypot(v.x,v.y);
        walk+=len;
        if(len>0 && walk>10 && OutlineDistance(end,contact)>10) {
            double inset=fmin(20,fmin(walk,OutlineDistance(end,contact))/4);
            DPoint p=OutlinePoint(round(end.x-sign*inset*v.y/len),round(end.y+sign*inset*v.x/len));
            if(!OutlineAppend(chain,p)) return 0;
        }
        start=end;
        edge=(edge+n+dir)%n;
    }
    return 0;
}

/* Intersect the two exterior distance fields at r, reprojecting to the
   nearest segment each iteration so rounded support edges work too. */
int JoinSolve(LayoutOutline *a,LayoutOutline *b,DPoint tip,DPoint other,
              double r,double step,LayoutOutline *s,int follow)
{
    DPoint v=OutlineSubtract(tip,other);
    DPoint center=JoinShift(tip,v,r/hypot(v.x,v.y)),p,q;
    int i,ea=0,eb=0,daDir=0,dbDir=0;
    double reach=2*OutlineDistance(tip,other)+6*r;
    if(follow) {
        ea=JoinEdge(a,tip); eb=JoinEdge(b,tip);
        DPoint u=OutlineSubtract(a->points[(ea+1)%a->count],a->points[ea]);
        DPoint w=OutlineSubtract(b->points[(eb+1)%b->count],b->points[eb]);
        double cross=OutlineCross(u,w);
        if(!cross) return 0;
        daDir=cross*RollingOrientation(b)>0?1:-1;
        dbDir=cross*RollingOrientation(a)>0?-1:1;
        if(!JoinWalk(a,b,tip,ea,daDir,r,reach,&center)) return 0;
    }
    DPoint seed=center;
    for(i=0;i<24;i++) {
        p=BarFoot(a,center); q=BarFoot(b,center);
        double da=AHClearance(a,center.x,center.y),db=AHClearance(b,center.x,center.y);
        if(fabs(da+r)<0.01 && fabs(db+r)<0.01) break;
        if(fabs(da)<1e-8 || fabs(db)<1e-8) {
            /* The initial chord can follow a straight support edge. */
            if(i) return 0;
            DPoint normal=OutlinePoint(-v.y,v.x);
            center=JoinShift(center,normal,0.25*r/hypot(v.x,v.y));
            continue;
        }
        DPoint x=OutlinePoint((p.x-center.x)/da,(p.y-center.y)/da);
        DPoint y=OutlinePoint((q.x-center.x)/db,(q.y-center.y)/db);
        double det=OutlineCross(x,y);
        if(fabs(det)<1e-6) return 0;
        center.x+=((r+da)*y.y-(r+db)*x.y)/det;
        center.y+=((r+db)*x.x-(r+da)*y.x)/det;
        if(follow ? OutlineDistance(seed,center)>2*r : OutlineDistance(tip,center)>6*r) return 0;
    }
    if(i==24) return 0;
    double start=atan2(p.y-center.y,p.x-center.x);
    double sweep=atan2(q.y-center.y,q.x-center.x)-start;
    if(sweep>M_PI) sweep-=2*M_PI;
    if(sweep<-M_PI) sweep+=2*M_PI;
    if(!OutlineAppendArc(s,center,r,start,sweep,0,0.5,1)) return 0;
    for(i=0;i<s->count;i++) {
        DPoint z=s->points[i];
        s->points[i]=OutlinePoint(round(z.x),round(z.y));
    }
    if(follow) {
        LayoutOutline left={0},right={0};
        int ok=JoinTrace(a,tip,p,ea,daDir,reach,&left) &&
               JoinTrace(b,tip,q,eb,dbDir,reach,&right);
        for(i=right.count-1;ok && i>=0;i--) ok=OutlineAppend(s,right.points[i]);
        if(ok) ok=OutlineAppend(s,OutlinePoint(round(tip.x),round(tip.y)));
        for(i=0;ok && i<left.count;i++) ok=OutlineAppend(s,left.points[i]);
        FreeLayoutOutline(&left);
        FreeLayoutOutline(&right);
        return ok && RoundedOutlineIsSimple(s);
    }
    v=OutlineSubtract(tip,center);
    double vlen=OutlineDistance(tip,center);
    if(vlen<1e-6) return 0;
    int saved=s->count;
    double depthScales[3]={1.0, 0.5, 0.25};
    for(i=0;i<3;i++) {
        DPoint anchor=JoinShift(tip,v,(r*depthScales[i])/vlen);
        anchor=OutlinePoint(round(anchor.x),round(anchor.y));
        s->count=saved;
        if(JoinBuried(a,b,p,anchor,step) && JoinBuried(a,b,q,anchor,step) &&
           OutlineAppend(s,anchor) && RoundedOutlineIsSimple(s)) return 1;
    }
    s->count=saved;
    return 0;
}

int JoinShoulder(LayoutOutline *a,LayoutOutline *b,DPoint tip,DPoint other,
                 double r,double step,LayoutOutline *s)
{
    if(JoinSolve(a,b,tip,other,r,step,s,0)) return 1;
    s->count=0;
    s->twiceArcArea=0;
    return JoinSolve(a,b,tip,other,r,step,s,1);
}

int JoinGap(LayoutOutline *a,LayoutOutline *b,DPoint p,DPoint q,
            double r,double step,LayoutOutline *s)
{
    double length=OutlineDistance(p,q);
    if(length>4*r || length<1) return 0;
    DPoint v=OutlinePoint((q.x-p.x)/length,(q.y-p.y)/length);
    DPoint normal=OutlinePoint(-v.y,v.x);
    double widths[3]={r/3.0, r/6.0, r/12.0};
    int w,i;
    for(w=0;w<3;w++) {
        double hw=fmax(20.0,widths[w]);
        s->count=0;
        s->twiceArcArea=0;
        for(i=0;i<4;i++) {
            DPoint end=i<2 ? JoinShift(p,v,-fmin(r/4.0,hw)) : JoinShift(q,v,fmin(r/4.0,hw));
            DPoint x=JoinShift(end,normal,(i==1 || i==2)?hw:-hw);
            if(!OutlineAppend(s,OutlinePoint(round(x.x),round(x.y)))) return 0;
        }
        int buried=1;
        for(i=0;i<4;i++)
            if(!JoinBuried(a,b,s->points[i],s->points[(i+1)%4],step)) { buried=0; break; }
        if(buried && RoundedOutlineIsSimple(s)) return 1;
    }
    s->count=0;
    return 0;
}
/* Identify the central plate in parent coordinates, never by cell name. */
int JoinCandidate(LayoutOutline *bar,LayoutOutline *plate,DPoint *tips)
{
    if (OutlineArea(plate)<=OutlineArea(bar)) return 0;
    BarHole a={0},b={0};
    a.shape=*bar;
    b.shape=*plate;
    if (!BarMeasure(&a) || !BarMeasure(&b) || BarApart(&a,&b,0)) return 0;
    return JoinCrossings(bar,plate,tips);
}

/* Fill any genuine air-gap pairs between the two outer shoulders. Test points
   slightly to both sides of the chord midpoint so a straight plate edge along
   the chord still detects an adjacent air pocket. */
int JoinFillSeamGaps(LayoutOutline *bar,LayoutOutline *plate,DPoint *tips,int n,
                     double radius,double step,LayoutOutline *patches,int maxPatches)
{
    int k,added=0;
    for(k=1;k+1<n-1;k+=2) {
        DPoint p=tips[k],q=tips[k+1];
        double len=OutlineDistance(p,q);
        if(len<1) continue;
        DPoint mid=OutlinePoint((p.x+q.x)/2.0,(p.y+q.y)/2.0);
        DPoint nrm=OutlinePoint(-(q.y-p.y)/len,(q.x-p.x)/len);
        double probe=fmin(50.0,len/4.0);
        DPoint m1=JoinShift(mid,nrm,probe), m2=JoinShift(mid,nrm,-probe);
        int air=(AHClearance(bar,mid.x,mid.y)<-1 && AHClearance(plate,mid.x,mid.y)<-1) ||
                (AHClearance(bar,m1.x,m1.y)<-1 && AHClearance(plate,m1.x,m1.y)<-1) ||
                (AHClearance(bar,m2.x,m2.y)<-1 && AHClearance(plate,m2.x,m2.y)<-1);
        if(!air) continue;
        if(added>=maxPatches) return -1;
        if(!JoinGap(bar,plate,p,q,radius,step,&patches[added]))
            return -1;
        added++;
    }
    return added;
}

int JoinBuild(LayoutOutline *bar,LayoutOutline *plate,DPoint *tips,int n,
              double radius,LayoutOutline *patch)
{
    double step=fmax(1,radius/64.0);
    if(n<2 || (n%2)!=0) return 0;
    if(!JoinShoulder(bar,plate,tips[0],tips[n-1],radius,step,patch) ||
       !JoinShoulder(bar,plate,tips[n-1],tips[0],radius,step,patch+1)) return 0;
    int gaps=JoinFillSeamGaps(bar,plate,tips,n,radius,step,patch+2,JoinMaxPatches-2);
    if(gaps<0) return 0;
    return 2+gaps;
}

int JoinClear(BarHole *hole,LayoutOutline *patch,int count,double gap)
{
    int i;
    for(i=0;i<count;i++) {
        BarHole part={0};
        part.shape=patch[i];
        if(!BarMeasure(&part)) return 0;
        if(!BarApart(hole,&part,gap) &&
           (!BarEdgeGap(&hole->shape,&patch[i],gap) || BarContains(&hole->shape,&part) ||
            BarContains(&patch[i],hole))) return 0;
    }
    return 1;
}

/* UPI: read each instance in parent coordinates without editing its master. */
int JoinRead(LInstance inst,LObject o,LayoutOutline *s)
{
    LTransform_Ex99 tr=LInstance_GetTransform_Ex99(inst);
    LPoint repeats=LInstance_GetRepeatCount(inst);
    int i;
    if(repeats.x!=1 || repeats.y!=1 || !ReadLayoutOutline(o,s,0,0.5,0)) return 0;
    CloseLayoutOutline(s);
    for(i=0;i<s->count;i++) {
        DPoint p=s->points[i];
        LPoint q=LPoint_Transform_Ex99(LPoint_Set(round(p.x),round(p.y)),tr);
        s->points[i]=OutlinePoint(q.x,q.y);
    }
    return s->count>=3;
}

static int JoinPatchSafe(LayoutOutline *plate,BarHole *holes,int nh,
                         LayoutOutline *patch,int count,double outerGap)
{
    int i;
    for(i=0;i<nh;i++) {
        BarHole *h=&holes[i];
        if(h->inside || AHClearance(plate,h->center.x,h->center.y)>=0) continue;
        if(!JoinClear(h,patch,count,outerGap)) return 0;
    }
    return 1;
}

/* Only scratch copies are transformed. The result references the join
   from its P2 cell so placing the P2 alone also places both shoulders. */
int JoinAutomatic(AHBuild *b,LCell source,LayoutOutline *bar,BarHole *holes,
                  int nh,BarRules *rules,int run)
{
    AHSet plates={0};
    LTransform_Ex99 path[32];
    LayoutOutline plate={0},patch[JoinMaxPatches]={0};
    DPoint tips[JoinMaxTips];
    int i,j,s,n=0,ok=1;
    char label[64];
    LMagnification mag={1,1};
    strcpy(rules->join,"No unique overlapping center P2 found. BAR only.");
    if(!AHCollect(b,source,b->p2,&plates,path,0)) {
        strcpy(rules->join,"Cannot read center P2 hierarchy. BAR only.");
        goto done;
    }
    /* Merge touching/overlapping 33/0 sub-cells (e.g. quarter plates) into
       connected components before testing overlap against the BAR. */
    if(plates.n>1 && !AHOperation(b,&plates,LBoolOp_OR,0,NULL)) {
        strcpy(rules->join,"Cannot merge center P2 hierarchy. BAR only.");
        goto done;
    }
    for(i=0;i<plates.n;i++) {
        LayoutOutline candidate={0};
        DPoint hit[JoinMaxTips];
        int hits=0;
        if(ReadLayoutOutline(plates.v[i],&candidate,0,0.5,0)) {
            CloseLayoutOutline(&candidate);
            if(candidate.count>=3 && BarFillVoids(&candidate))
                hits=JoinCandidate(bar,&candidate,hit);
        }
        if(!hits || n) {
            FreeLayoutOutline(&candidate);
            if(hits) {
                strcpy(rules->join,"Multiple overlapping P2 candidates. BAR only.");
                goto done;
            }
            continue;
        }
        plate=candidate;
        n=hits;
        memcpy(tips,hit,(size_t)n*sizeof(DPoint));
    }
    if(!n) {
        snprintf(rules->join,sizeof(rules->join),
                 "No unique overlapping center P2 found (33/0 pieces: %d). BAR only.",plates.n);
        goto done;
    }
    double radii[AHTierCount],chosenR[2]={0,0};
    AHFilletRadii(rules->radius,rules->minRadius,radii);
    int shoulderOk[2]={0,0};
    for(s=0;s<2;s++) {
        DPoint tip=s ? tips[n-1] : tips[0];
        DPoint other=s ? tips[0] : tips[n-1];
        for(j=0;j<AHTierCount;j++) {
            if(j && radii[j]==radii[j-1]) continue;
            double step=fmax(1,radii[j]/64.0);
            FreeLayoutOutline(&patch[s]);
            memset(&patch[s],0,sizeof(patch[s]));
            if(JoinShoulder(bar,&plate,tip,other,radii[j],step,&patch[s]) &&
               JoinPatchSafe(&plate,holes,nh,&patch[s],1,rules->outer)) {
                shoulderOk[s]=1;
                chosenR[s]=radii[j];
                break;
            }
        }
    }
    if(!shoulderOk[0] || !shoulderOk[1]) {
        snprintf(rules->join,sizeof(rules->join),
                 "No safe transition at requested radii (crossings=%d, shoulders=%d/%d). BAR only.",
                 n,shoulderOk[0],shoulderOk[1]);
        goto done;
    }
    double gapR=fmin(chosenR[0],chosenR[1]);
    int gaps=JoinFillSeamGaps(bar,&plate,tips,n,gapR,fmax(1,gapR/64.0),patch+2,JoinMaxPatches-2);
    if(gaps<0 || (gaps>0 && !JoinPatchSafe(&plate,holes,nh,patch+2,gaps,rules->outer))) {
        /* Keep safe shoulders even if a tiny interior gap patch failed clearance. */
        for(i=2;i<JoinMaxPatches;i++) {
            FreeLayoutOutline(&patch[i]);
            memset(&patch[i],0,sizeof(patch[i]));
        }
        gaps=0;
    }
    int count=2+gaps;
    ok=0;
    snprintf(label,sizeof(label),"XBAR%d_Join",run);
    LCell dest=LCell_New(LCell_GetFile(source),label);
    if(!dest) goto done;
    b->cells[AHReview]=dest;
    for(i=0;i<count;i++) if(!WriteRoundedOutline(dest,b->p2,&patch[i])) goto done;
    if(!LInstance_New_Ex99(b->cells[AHP2],dest,LTransform_Set_Ex99(0,0,0,mag),
                            LPoint_Set(1,1),LPoint_Set(0,0))) goto done;
    double unit=LFile_IntUtoMicrons(LCell_GetFile(source),1);
    snprintf(rules->join,sizeof(rules->join),"%s: shoulders R=%.3f/%.3f um, %d gap(s) filled.",
             label,chosenR[0]*unit,chosenR[1]*unit,gaps);
    ok=1;
done:
    free(plates.v);
    FreeLayoutOutline(&plate);
    for(i=0;i<JoinMaxPatches;i++) FreeLayoutOutline(&patch[i]);
    return ok;
}

void JoinP2Bar(LCell source)
{
    LFile file=LCell_GetFile(source);
    LLayer p2=LLayer_FindGDS(file,33,0),ah=LLayer_FindGDS(file,50,0);
    LDialogItem fields[]={{"BAR P2 instance",""},{"Center P2 instance",""},{"AH instance",""},
                          {"Transition radius (um)","4"},{"Outside AH gap (um)","2.3"}};
    LCoord radius,gap;
    LInstance inst[3];
    LayoutOutline src[2]={0},patch[JoinMaxPatches]={0},hole={0};
    DPoint tips[JoinMaxTips];
    LObject obj;
    LCell dest=NULL;
    LMagnification mag={1,1};
    int i,j,n,ok=0;
    char label[80],message[256]="Enter three different single instances with P2 and AH polygons.";
    if(!LDialog_MultiLineInputBox("Join P2 BAR",fields,5)) return;
    if(!p2 || !ah || !ReadLayoutDistance(file,fields[3].value,&radius) ||
       !ReadLayoutDistance(file,fields[4].value,&gap) || radius<2 || gap<1) {
        LDialog_AlertBox("Check layers 33/0 and 50/0 and use positive distances.");
        return;
    }
    for(i=0;i<3;i++) {
        if(!fields[i].value[0]) goto done;
        inst[i]=LInstance_Find(source,fields[i].value);
        if(!inst[i]) goto done;
        for(j=0;j<i;j++) if(inst[i]==inst[j]) goto done;
    }
    for(i=0;i<2;i++) {
        obj=LObject_GetList(LInstance_GetCell(inst[i]),p2);
        if(!obj || LObject_GetNext(obj) || !JoinRead(inst[i],obj,&src[i])) goto done;
    }
    n=JoinCrossings(src,src+1,tips);
    strcpy(message,"Need one overlapping BAR junction with two shoulders.");
    if(!n) goto done;
    strcpy(message,"Cannot fit tangent transitions at this radius. Check the junction or reduce the radius.");
    int count=JoinBuild(src,src+1,tips,n,radius,patch);
    if(!count) goto done;
    strcpy(message,"Cannot read AH polygons in the specified instance.");
    obj=LObject_GetList(LInstance_GetCell(inst[2]),ah);
    if(!obj) goto done;
    for(;obj;obj=LObject_GetNext(obj)) {
        BarHole h={0};
        if(!JoinRead(inst[2],obj,&hole)) goto done;
        h.shape=hole;
        if(!BarMeasure(&h)) goto done;
        if(AHClearance(src,h.center.x,h.center.y)<0 &&
           AHClearance(src+1,h.center.x,h.center.y)<0) {
            if(!JoinClear(&h,patch,count,gap)) {
                strcpy(message,"Transition violates outside AH clearance. Reduce the radius.");
                goto done;
            }
        }
        FreeLayoutOutline(&hole);
        memset(&hole,0,sizeof(hole));
    }
    snprintf(label,sizeof(label),"P2Join_%s_%s",fields[0].value,fields[1].value);
    if(LCell_Find(file,label)) {
        strcpy(message,"A join cell for this instance pair already exists.");
        goto done;
    }
    strcpy(message,"Could not create the transition cell.");
    dest=LCell_New(file,label);
    if(!dest) goto done;
    for(i=0;i<count;i++) if(!WriteRoundedOutline(dest,p2,&patch[i])) goto done;
    if(!LInstance_New_Ex99(source,dest,LTransform_Set_Ex99(0,0,0,mag),LPoint_Set(1,1),LPoint_Set(0,0))) goto done;
    ok=1;
    snprintf(message,sizeof(message),"%s: two tangent shoulders, %d gap filled. Original cells unchanged.",label,count-2);
done:
    if(!ok && dest) LCell_Delete(dest);
    for(i=0;i<2;i++) FreeLayoutOutline(&src[i]);
    for(i=0;i<JoinMaxPatches;i++) FreeLayoutOutline(&patch[i]);
    FreeLayoutOutline(&hole);
    LDialog_AlertBox(message);
}
#endif
