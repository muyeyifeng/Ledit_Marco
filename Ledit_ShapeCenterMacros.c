/*
 * Place marker circles at individual or combined shape centroids.
 *
 * Copyright (c) 2024 muyeyifeng
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
module ShapeCenterMacros
{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ldata.h" /* Main UPI header. */
#include "Ledit_MacroUndo.h"
#include "Ledit_OutputLayer.h"

#include <limits.h>
#include "Ledit_Outline.h"

    /* Keep the layout's vertex order, including concave edges. Translate
       before taking cross products to avoid cancellation far from zero. */
    int ShapeMoments(const DPoint *points, int count, DPoint *center, double *area)
    {
        if (count<3) return 0;
        double sum=0, x=0, y=0;
        int i;
        for (i=1;i<count-1;i++) {
            DPoint a=OutlineSubtract(points[i],points[0]);
            DPoint b=OutlineSubtract(points[i+1],points[0]);
            double cross=OutlineCross(a,b);
            sum+=cross;
            x+=(a.x+b.x)*cross;
            y+=(a.y+b.y)*cross;
        }
        if (!isfinite(sum) || fabs(sum)<1e-9) return 0;
        *center=OutlinePoint(points[0].x+x/(3*sum),points[0].y+y/(3*sum));
        *area=fabs(sum)/2;
        return fabs(center->x)<=WORLD_MAX && fabs(center->y)<=WORLD_MAX;
    }

    void AddAreaCenter(DPoint *group, double *total, DPoint center, double area)
    {
        *total+=area;
        group->x+=(center.x-group->x)*(area/(*total));
        group->y+=(center.y-group->y)*(area/(*total));
    }

    int ReadShapeCenter(LObject object, DPoint *center, double *area)
    {
        if (!object) return 0;
        LShapeType shape=LObject_GetShape(object);
        if (shape==LCircle) {
            LPoint p=LCircle_GetCenter(object);
            double r=LCircle_GetRadius(object);
            *center=OutlinePoint(p.x,p.y);
            *area=M_PI*r*r;
            return r>0;
        }
        if (shape!=LPolygon && shape!=LBox) return 0;
        LayoutOutline outline={0};
        int ok=ReadLayoutOutline(object,&outline,0,0.1,0);
        CloseLayoutOutline(&outline);
        ok=ok && ShapeMoments(outline.points,outline.count,center,area);
        FreeLayoutOutline(&outline);
        return ok;
    }

    /* Legacy all-circle mode uses the polygon of centers, not disk areas. */
    DPoint centerPole;

    int CompareCenterAngles(const void *a, const void *b)
    {
        DPoint p=OutlineSubtract(*(const DPoint *)a,centerPole);
        DPoint q=OutlineSubtract(*(const DPoint *)b,centerPole);
        double angle=atan2(p.y,p.x)-atan2(q.y,q.x);
        if (!angle) angle=OutlineDot(p,p)-OutlineDot(q,q);
        return (angle>0)-(angle<0);
    }

    DPoint CircleGroupCenter(DPoint *points, int n)
    {
        int i,pole=0;
        DPoint mean=OutlinePoint(0,0),center;
        double area;
        for (i=0;i<n;i++) {
            mean.x+=points[i].x;
            mean.y+=points[i].y;
            if (points[i].y<points[pole].y ||
                (points[i].y==points[pole].y && points[i].x<points[pole].x)) pole=i;
        }
        centerPole=points[pole];
        qsort(points,n,sizeof(*points),CompareCenterAngles);
        if (ShapeMoments(points,n,&center,&area)) return center;
        return OutlinePoint(mean.x/n,mean.y/n);
    }

    void DrawCircleAtSelectionCenter(void)
    {
        LCell cell=LCell_GetVisible();
        LSelection item;
        int n=0,allCircles=1;
        for (item=LSelection_GetList();item;item=LSelection_GetNext(item)) n++;
        if (!n) {
            LDialog_AlertBox("Select polygons, boxes or circles.");
            return;
        }
        DPoint *points=malloc(n*sizeof(*points));
        if (!points) {
            LDialog_AlertBox("Cannot allocate center coordinates.");
            return;
        }
        DPoint group=OutlinePoint(0,0);
        double total=0;
        int i=0;
        for (item=LSelection_GetList();item;item=LSelection_GetNext(item)) {
            LObject object=LSelection_GetObject(item);
            double area;
            if (!ReadShapeCenter(object,&points[i],&area)) {
                LDialog_AlertBox("Select only readable polygons, boxes or circles with positive area.");
                free(points);
                return;
            }
            if (LObject_GetShape(object)!=LCircle) allCircles=0;
            AddAreaCenter(&group,&total,points[i],area);
            i++;
        }
        const char *modes[]={"Area centroid of selection","One circle per object","Center of circle pattern"};
        int mode=n==1 ? 0 : LDialog_PickList("Circle placement",modes,allCircles ? 3 : 2,allCircles ? 2 : 0);
        if (mode==2) group=CircleGroupCenter(points,n);
        if (mode>=0 && mode<3) {
            LDialogItem fields[]={{"Radius (um)","1"}};
            LCoord radius;
            if (LDialog_MultiLineInputBox("Draw circle at shape center",fields,1)) {
                if (!ReadLayoutDistance(LCell_GetFile(cell),fields[0].value,&radius) || radius<=0)
                    LDialog_AlertBox("Enter a positive radius at least one database unit.");
                else {
                    LLayer layer=PickOutputLayer(cell);
                    int count=mode==1 ? n : 1;
                    for (i=0;layer && i<count;i++) {
                        DPoint p=mode==1 ? points[i] : group;
                        if (!LCircle_New(cell,layer,LPoint_Set(round(p.x),round(p.y)),radius)) {
                            LDialog_AlertBox("Could not create all marker circles.");
                            break;
                        }
                    }
                    if (layer) LDisplay_Refresh();
                }
            }
        }
        free(points);
    }

    DEFINE_UNDOABLE_MACRO(UndoableDrawCircleAtSelectionCenter, DrawCircleAtSelectionCenter, "Draw Center Circle")

    void RegisterShapeCenterMacros(void)
    {
        LMacro_Register("Draw_Circle_At_Shape_Center", "UndoableDrawCircleAtSelectionCenter");
    }
} /* End of ShapeCenterMacros. */

RegisterShapeCenterMacros();
