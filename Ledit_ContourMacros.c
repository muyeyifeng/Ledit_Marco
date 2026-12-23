/*
 * Build tangent rings and derive polygon contours from ordered arrangements of circles.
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
module ContourMacros
{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include "ldata.h" /* Main UPI header. */
#include "Ledit_MacroUndo.h"
#include "Ledit_OutputLayer.h"
#include "Ledit_Outline.h"
#include "Ledit_ArbitraryCircleContour.h"
    double CalculatePolarAngle(LPoint p1, LPoint p2);
    int CreateCircleTangentRings(LLayer outputLayer, LObject object1, LObject object2, long radius, LObject **torus);
    int CreateWireTangentRings(LLayer outputLayer, LObject object1, LObject object2, long radius, LObject **torus);
    double DistanceBetweenPoints(LPoint point1, LPoint point2);
    double CalculateVectorAngleCosine(LPoint point1, LPoint point2);
    void DrawTangentRing();
    void CreateRegularContour(LLayer outputLayer, LObject * orderedObjects, int orderedObjectNum, long innerDistance, long outerDistance, long referenceRadius, long minDistance, long RoundRadius, LPoint *helperCenters);
    void CalculateLineCoefficients(LPoint p1, LPoint p2, double **abc);
    bool FindNextBoundaryCircle(LObject * orderedObjects, int orderedObjectNum, LObject *objects, int objectNum, double search_max_radius, double search_min_radius);
    int CountSelectedObjects(LSelection selection);
    void OrderRegularBoundary(LLayer outputLayer, LObject * objects, int objectNum, long innerDistance, long outerDistance, long referenceRadius, long RoundRadius, LPoint *helperCenters);
    void SelectBoundaryCirclesByNeighborCount(LSelection selection, long search_radius);
    void SelectBoundaryCircles();
    void RegisterContourMacros(void);

    void DrawTangentRing()
    {
        LLayer outputLayer = PickOutputLayer(LCell_GetVisible());
        if (outputLayer == NULL)
            return;

        LCell Cell_Now = LCell_GetVisible();
        LSelection selection = LSelection_GetList();
        int selectedObjectNumber = CountSelectedObjects(selection);
        if (selectedObjectNumber != 2)
        {
            LDialog_AlertBox("Just Support 2 Object");
            return;
        }

        LObject object1 = LSelection_GetObject(selection);
        selection = LSelection_GetNext(selection);
        LObject object2 = LSelection_GetObject(selection);

        LDialogItem Dialog_Items[2] = {{"Tangent Circle InnerRadius (um)", "1"},
                                       {"Ring width (um)", "1"}};
        long radius;
        long thickness;
        if (LDialog_MultiLineInputBox("Tangent Circle Radius", Dialog_Items, 2))
        {
            // To make sure torus inner other objects: radius + 10 nm
            radius = (long)(atof(Dialog_Items[0].value) * 1000) + 10; // get the radius
            thickness = (long)(atof(Dialog_Items[1].value) * 1000);   // get the thickness
        }
        else
        {
            return;
        }

        long *x1;
        long *y1;
        long *x2;
        long *y2;
        LObject *torus;
        int rootPoints = 0;
        if (LObject_GetShape(object1) == 1 && LObject_GetShape(object2) == 1)
        {
            rootPoints = CreateCircleTangentRings(outputLayer, object1, object2, radius, &torus);
        }
        if ((LObject_GetShape(object1) == 1 && LObject_GetShape(object2) == 2) || (LObject_GetShape(object1) == 2 && LObject_GetShape(object2) == 1))
        {
            rootPoints = CreateWireTangentRings(outputLayer, object1, object2, radius, &torus);
        }
        while (rootPoints > 0)
        {
            LTorusParams tParams;
            LTorus_GetParams(torus[rootPoints - 1], &tParams);
            tParams.nInnerRadius = radius;
            tParams.nOuterRadius = radius + thickness;
            LTorus_SetParams(Cell_Now, torus[rootPoints - 1], &tParams);
            rootPoints--;
        }
        LDisplay_Refresh();
    }

    /* Convert the two-vertex wire to a line and solve for candidate tangent arc centers. */
    int CreateWireTangentRings(LLayer outputLayer, LObject object1, LObject object2, long radius, LObject **torus)
    {
        *torus = (LObject *)malloc(4 * sizeof(LObject));
        LObject circle = LObject_GetShape(object1) == 1 ? object1 : object2;
        LObject wire = LObject_GetShape(object1) == 2 ? object1 : object2;

        LCell Cell_Now = LCell_GetVisible();
        // LFile File_Now = LCell_GetFile(Cell_Now);

        if (LVertex_GetCount(wire) != 2)
        {
            LDialog_AlertBox("Just Support 2 Point Wire");
            return 0;
        }
        LVertex vertex = LObject_GetVertexList(wire);
        LPoint point1 = LVertex_GetPoint(vertex);
        vertex = LVertex_GetNext(vertex);
        LPoint point2 = LVertex_GetPoint(vertex);
        double *abc;
        CalculateLineCoefficients(point1, point2, &abc);
        double rad = 0.0;

        double a = abc[0];
        double b = abc[1];
        double c = abc[2];

        LPoint center = LCircle_GetCenter(circle);
        double delta = a * center.x + b * center.y + c;

        if (fabs(b) < 1e-6)
        {
            rad = 3 * M_PI / 2;
        }
        else
        {
            rad = -atan(a / b);
        }

        double distance = fabs(delta) / sqrt(a * a + b * b);
        long r = LCircle_GetRadius(circle);
        // if line outside of circle
        if (distance > r + 2 * radius && r < distance)
        {
            LDialog_AlertBox(LFormat("%fx + %fy + %f = 0", a, b, c));
            LDialog_AlertBox(LFormat("y = %fx + %f", -a / b, -c / b));
            LDialog_AlertBox(LFormat("No root: distance: %f, r + 2 * radius: %ld", distance, r + 2 * radius));
            return 0;
        }

        double theta = acos((distance - radius) / (r + radius));
        double rho1 = delta < 0 ? rad + M_PI / 2 - theta : rad - M_PI / 2 - theta;
        double rho2 = delta < 0 ? rad + M_PI / 2 + theta : rad - M_PI / 2 + theta;
        long xx1 = center.x + (r + radius) * cos(rho1);
        long yy1 = center.y + (r + radius) * sin(rho1);
        long xx2 = center.x + (r + radius) * cos(rho2);
        long yy2 = center.y + (r + radius) * sin(rho2);

        LPoint p1 = LPoint_Set(xx1, yy1);
        double rad1 = rho1 + M_PI;
        double rad2 = delta < 0 ? rad + M_PI / 2 : rad + 3 * M_PI / 2;
        rad1 = fmod(rad1, 2 * M_PI);
        rad2 = fmod(rad2, 2 * M_PI);
        LTorusParams tParams1;
        tParams1.ptCenter = p1;
        tParams1.nInnerRadius = 1000;
        tParams1.nOuterRadius = 2000;
        // reset in DrawTangentRing()
        if (fabs(rad1 - rad2) > M_PI)
        {
            tParams1.dStartAngle = fmax(fabs(rad1), fabs(rad2)) * 180 / M_PI;
            tParams1.dStopAngle = fmin(fabs(rad1), fabs(rad2)) * 180 / M_PI;
        }
        else
        {
            tParams1.dStartAngle = fmin(fabs(rad1), fabs(rad2)) * 180 / M_PI;
            tParams1.dStopAngle = fmax(fabs(rad1), fabs(rad2)) * 180 / M_PI;
        }

        (*torus)[0] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams1);
        LPoint p2 = LPoint_Set(xx2, yy2);
        double rad3 = rho2 + M_PI;
        double rad4 = rad2;
        rad3 = fmod(rad3, 2 * M_PI);
        rad4 = fmod(rad4, 2 * M_PI);
        LTorusParams tParams2;
        tParams2.ptCenter = p2;
        tParams2.nInnerRadius = 1000;
        tParams2.nOuterRadius = 2000;
        // set in DrawTangentRing()
        if (fabs(rad3 - rad4) > M_PI)
        {
            tParams2.dStartAngle = fmax(fabs(rad3), fabs(rad4)) * 180 / M_PI;
            tParams2.dStopAngle = fmin(fabs(rad3), fabs(rad4)) * 180 / M_PI;
        }
        else
        {
            tParams2.dStartAngle = fmin(fabs(rad3), fabs(rad4)) * 180 / M_PI;
            tParams2.dStopAngle = fmax(fabs(rad3), fabs(rad4)) * 180 / M_PI;
        }

        (*torus)[1] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams2);
        // specially line cross circle
        if (r > distance)
        {
            theta = acos((distance + radius) / (r + radius));
            double rho3 = delta < 0 ? rad + M_PI / 2 - theta : rad - M_PI / 2 - theta;
            double rho4 = delta < 0 ? rad + M_PI / 2 + theta : rad - M_PI / 2 + theta;
            long xx3 = center.x + (r + radius) * cos(rho3);
            long yy3 = center.y + (r + radius) * sin(rho3);
            long xx4 = center.x + (r + radius) * cos(rho4);
            long yy4 = center.y + (r + radius) * sin(rho4);

            LPoint p3 = LPoint_Set(xx3, yy3);
            double rad5 = rho3 + M_PI;
            double rad6 = delta > 0 ? rad + M_PI / 2 : rad + 3 * M_PI / 2;
            rad5 = fmod(rad5, 2 * M_PI);
            rad6 = fmod(rad6, 2 * M_PI);
            LTorusParams tParams3;
            tParams3.ptCenter = p3;
            tParams3.nInnerRadius = 1000;
            tParams3.nOuterRadius = 2000;
            // reset in DrawTangentRing()
            if (fabs(rad5 - rad6) > M_PI)
            {
                tParams3.dStartAngle = fmax(fabs(rad5), fabs(rad6)) * 180 / M_PI;
                tParams3.dStopAngle = fmin(fabs(rad5), fabs(rad6)) * 180 / M_PI;
            }
            else
            {
                tParams3.dStartAngle = fmin(fabs(rad5), fabs(rad6)) * 180 / M_PI;
                tParams3.dStopAngle = fmax(fabs(rad5), fabs(rad6)) * 180 / M_PI;
            }

            (*torus)[2] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams3);

            LPoint p4 = LPoint_Set(xx4, yy4);
            double rad7 = rho4 + M_PI;
            double rad8 = rad6;
            rad7 = fmod(rad7, 2 * M_PI);
            rad8 = fmod(rad8, 2 * M_PI);
            LTorusParams tParams4;
            tParams4.ptCenter = p4;
            tParams4.nInnerRadius = 1000;
            tParams4.nOuterRadius = 2000;
            // reset in DrawTangentRing()
            if (fabs(rad7 - rad8) > M_PI)
            {
                tParams4.dStartAngle = fmax(fabs(rad7), fabs(rad8)) * 180 / M_PI;
                tParams4.dStopAngle = fmin(fabs(rad7), fabs(rad8)) * 180 / M_PI;
            }
            else
            {
                tParams4.dStartAngle = fmin(fabs(rad7), fabs(rad8)) * 180 / M_PI;
                tParams4.dStopAngle = fmax(fabs(rad7), fabs(rad8)) * 180 / M_PI;
            }

            (*torus)[3] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams4);
            return 4;
        }
        return 2;
    }

    /* Intersect the offset circles to find centers tangent to both source circles. */
    int CreateCircleTangentRings(LLayer outputLayer, LObject object1, LObject object2, long radius, LObject **torus)
    {
        *torus = (LObject *)malloc(2 * sizeof(LObject));
        LCell Cell_Now = LCell_GetVisible();
        // LFile File_Now = LCell_GetFile(Cell_Now);

        LPoint centerp1 = LCircle_GetCenter(object1);
        LPoint centerp2 = LCircle_GetCenter(object2);
        long R1 = LCircle_GetRadius(object1) + radius;
        long R2 = LCircle_GetRadius(object2) + radius;

        long x1 = centerp1.x;
        long y1 = centerp1.y;

        long x2 = centerp2.x;
        long y2 = centerp2.y;

        double d = sqrt((double)(x2 - x1) * (x2 - x1) + (double)(y2 - y1) * (y2 - y1));

        if (d > R1 + R2 || d < fabs(R1 - R2))
        {
            return 0;
        }
        else if (d == 0 && R1 == R2)
        {
            return -1;
        }
        else
        {
            double a = ((double)R1 * R1 - (double)R2 * R2 + d * d) / (2 * d);
            double h = sqrt((double)R1 * R1 - a * a);

            double xMid = x1 + a * (x2 - x1) / d;
            double yMid = y1 + a * (y2 - y1) / d;

            long xx1 = (long)(xMid + h * (y2 - y1) / d);
            long yy1 = (long)(yMid - h * (x2 - x1) / d);

            long xx2 = (long)(xMid - h * (y2 - y1) / d);
            long yy2 = (long)(yMid + h * (x2 - x1) / d);

            LPoint p1 = LPoint_Set(xx1, yy1);
            double rad1 = CalculatePolarAngle(p1, centerp1);
            double rad2 = CalculatePolarAngle(p1, centerp2);
            LTorusParams tParams1;
            tParams1.ptCenter = p1;
            tParams1.nInnerRadius = 1000;
            tParams1.nOuterRadius = 2000;
            // reset in DrawTangentRing()
            if (fabs(rad1 - rad2) > M_PI)
            {
                tParams1.dStartAngle = fmax(fabs(rad1), fabs(rad2)) * 180 / M_PI;
                tParams1.dStopAngle = fmin(fabs(rad1), fabs(rad2)) * 180 / M_PI;
            }
            else
            {
                tParams1.dStartAngle = fmin(fabs(rad1), fabs(rad2)) * 180 / M_PI;
                tParams1.dStopAngle = fmax(fabs(rad1), fabs(rad2)) * 180 / M_PI;
            }

            (*torus)[0] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams1);
            LPoint p2 = LPoint_Set(xx2, yy2);
            double rad3 = CalculatePolarAngle(p2, centerp1);
            double rad4 = CalculatePolarAngle(p2, centerp2);
            LTorusParams tParams2;
            tParams2.ptCenter = p2;
            tParams2.nInnerRadius = 1000;
            tParams2.nOuterRadius = 2000;
            // reset in DrawTangentRing()
            if (fabs(rad3 - rad4) > M_PI)
            {
                tParams2.dStartAngle = fmax(fabs(rad3), fabs(rad4)) * 180 / M_PI;
                tParams2.dStopAngle = fmin(fabs(rad3), fabs(rad4)) * 180 / M_PI;
            }
            else
            {
                tParams2.dStartAngle = fmin(fabs(rad3), fabs(rad4)) * 180 / M_PI;
                tParams2.dStopAngle = fmax(fabs(rad3), fabs(rad4)) * 180 / M_PI;
            }

            (*torus)[1] = LTorus_CreateNew(Cell_Now, outputLayer, &tParams2);
            return 2;
        }
    }

    double CalculatePolarAngle(LPoint p1, LPoint p2)
    {
        // Calculate the differences between the two points
        double deltaX = p2.x - p1.x;
        double deltaY = p2.y - p1.y;

        // Use the arctangent function to calculate the polar angle
        double angle = atan2(deltaY, deltaX);
        if (angle < 0)
            angle = 2 * M_PI + angle;
        return angle;
    }

    int CountSelectedObjects(LSelection selection)
    {
        int counter = 0;
        while (selection != NULL)
        {
            selection = LSelection_GetNext(selection);
            counter++;
        }
        return counter;
    }

    void CalculateLineCoefficients(LPoint p1, LPoint p2, double **abc)
    {
        *abc = (double *)malloc(3 * sizeof(double));
        if (p2.x - p1.x != 0)
        {
            // Calculate the slope m
            double m = (double)(p2.y - p1.y) / (p2.x - p1.x);
            // Convert to standard form ax + by + c = 0
            (*abc)[0] = (double)(p2.y - p1.y) / (p1.x - p2.x);
            (*abc)[1] = 1.0;
            (*abc)[2] = ((double)p2.y * p1.x - (double)p1.y * p2.x) / (p2.x - p1.x);
        }
        else
        {
            // If slope does not exist, the line is vertical, and the equation is x = x1
            (*abc)[0] = 1.0;
            (*abc)[1] = 0.0;
            (*abc)[2] = -p1.x;
        }
        // y = kx +b
        // k = -a / b
    }

    double DistanceBetweenPoints(LPoint point1, LPoint point2)
    {
        return sqrt((double)(point1.x - point2.x) * (double)(point1.x - point2.x) + (double)(point1.y - point2.y) * (point1.y - point2.y));
    }

    /* Use the number of nearby circles to identify sites on the edge of the array. */
    void SelectBoundaryCirclesByNeighborCount(LSelection selection, long search_radius)
    {
        // LSelection selection = LSelection_GetList();
        while (selection != NULL)
        {
            LObject selectedObject = LSelection_GetObject(selection);
            LShapeType selectedShapeType = LObject_GetShape(selectedObject);
            if (selectedShapeType != 1)
                return;
            selection = LSelection_GetNext(selection);
        }

        selection = LSelection_GetList();
        int objectNum = CountSelectedObjects(selection);
        LObject *objects = (LObject *)malloc(objectNum * sizeof(LObject));

        int i, j;
        for (i = 0; i < objectNum; i++)
        {
            objects[i] = LSelection_GetObject(selection);
            selection = LSelection_GetNext(selection);
        }

        LSelection_DeselectAll();

        LObject *boundaryObjects = (LObject *)malloc(objectNum * sizeof(LObject));
        int boundaryObjectCount = 0;
        for (i = 0; i < objectNum; i++)
        {
            int counter = 0;
            LObject object1 = objects[i];
            LPoint center1 = LCircle_GetCenter(object1);
            for (j = 0; j < objectNum; j++)
            {
                LObject object2 = objects[j];
                LPoint center2 = LCircle_GetCenter(object2);
                if (DistanceBetweenPoints(center1, center2) < search_radius)
                {
                    counter++;
                }
            }
            if (counter < 7)
            {
                boundaryObjects[boundaryObjectCount] = object1;
                boundaryObjectCount++;
                LSelection_AddObject(object1);
            }
            counter = 0;
        }
        LDisplay_Refresh();
    }

    void SelectBoundaryCircles()
    {
        LDialogItem Dialog_Items[1] = {{"Radius (um) (Inf)", "0"}};
        double search_radius;
        if (LDialog_MultiLineInputBox("Select boundary circles", Dialog_Items, 1))
        {
            search_radius = (long)(atof(Dialog_Items[0].value) * 1000); // get the Scale Factor
        }
        else
        {
            return;
        }
        LSelection selection = LSelection_GetList();
        SelectBoundaryCirclesByNeighborCount(selection, search_radius);
    }

    bool FindNextBoundaryCircle(LObject * orderedObjects, int orderedObjectNum, LObject *objects, int objectNum, double search_max_radius, double search_min_radius)
    {

        if (orderedObjectNum > objectNum)
            return false;
        if (orderedObjectNum == objectNum)
        {
            LPoint firstObjectCenter = LCircle_GetCenter(orderedObjects[0]);
            LPoint lastObjectCenter = LCircle_GetCenter(orderedObjects[orderedObjectNum - 1]);
            double distance = DistanceBetweenPoints(firstObjectCenter, lastObjectCenter);
            if (distance < search_max_radius && distance > search_min_radius)
            {
                return true;
            }
            else
            {
                return false;
            }
        }
        int i, j;
        LObject thisObject = orderedObjects[orderedObjectNum - 1];
        LPoint center1 = LCircle_GetCenter(thisObject);
        for (i = 1; i < objectNum; i++)
        {
            LPoint center2 = LCircle_GetCenter(objects[i]);
            bool isExist = false;
            for (j = 0; j < orderedObjectNum; j++)
            {
                LPoint center3 = LCircle_GetCenter(orderedObjects[j]);
                if (center3.x == center2.x && center3.y == center2.y)
                {
                    isExist = true;
                    break;
                }
            }
            if (isExist)
                continue;
            if (DistanceBetweenPoints(center1, center2) < search_max_radius && DistanceBetweenPoints(center1, center2) > search_min_radius)
            {
                orderedObjects[orderedObjectNum] = objects[i];
                orderedObjectNum++;
                if (FindNextBoundaryCircle(orderedObjects, orderedObjectNum, objects, objectNum, search_max_radius, search_min_radius))
                {
                    return true;
                }
                else
                {
                    orderedObjectNum--;
                }
            }
        }
        return false;
    }

    LLayer CreateBoundaryHelperLayer(LFile file)
    {
        LLayer last = NULL, layer;
        for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
            last = layer;

        char name[40];
        int suffix;
        for (suffix = 1; suffix <= 10000; suffix++)
        {
            snprintf(name, sizeof(name), "Boundary_Helpers_%d", suffix);
            if (LLayer_Find(file, name) != NULL)
                continue;
            if (LLayer_New(file, last, name) != LStatusOK)
                break;
            return LLayer_Find(file, name);
        }
        return NULL;
    }

    void PublishBoundaryHelpers(LCell cell, const LPoint *centers, int count, LCoord radius)
    {
        if (centers == NULL || count == 0)
            return;
        LLayer layer = CreateBoundaryHelperLayer(LCell_GetFile(cell));
        if (layer == NULL)
        {
            LDialog_AlertBox("Boundary created. Could not create the helper circle layer.");
            return;
        }

        int i;
        for (i = 0; i < count; i++)
        {
            if (LCircle_New(cell, layer, centers[i], radius) == NULL)
            {
                LDialog_AlertBox("Boundary created. Could not draw all helper circles.");
                return;
            }
        }
    }

    LObject *ReadBoundaryCircleSelection(int *count)
    {
        LSelection selection = LSelection_GetList();
        *count = CountSelectedObjects(selection);
        if (*count == 0)
            return NULL;

        LObject *objects = malloc((size_t)*count * sizeof(*objects));
        if (objects == NULL)
            return NULL;
        int i;
        for (i = 0; i < *count; i++, selection = LSelection_GetNext(selection))
        {
            objects[i] = LSelection_GetObject(selection);
            if (objects[i] == NULL || LObject_GetShape(objects[i]) != LCircle)
            {
                free(objects);
                return NULL;
            }
        }
        return objects;
    }

    void DrawArbitraryCircleBoundary(void)
    {
        LCell cell = LCell_GetVisible();
        if (cell == NULL)
            return;
        int count;
        LObject *circles = ReadBoundaryCircleSelection(&count);
        if (circles == NULL)
        {
            LDialog_AlertBox("Select one or more circles.");
            return;
        }

        LDialogItem fields[] = {{"Distance from circle edge (um)", "1"},
                                {"Smoothing radius (um)", "1"}};
        if (!LDialog_MultiLineInputBox("Arbitrary circle boundary", fields, 2))
        {
            free(circles);
            return;
        }
        LFile file = LCell_GetFile(cell);
        LCoord distance, smoothing;
        if (!ReadLayoutDistance(file, fields[0].value, &distance) ||
            !ReadLayoutDistance(file, fields[1].value, &smoothing))
        {
            free(circles);
            LDialog_AlertBox("Enter nonnegative distances and smoothing radius.");
            return;
        }

        BoundaryDisk *disks = malloc((size_t)count * sizeof(*disks));
        if (disks == NULL)
        {
            free(circles);
            LDialog_AlertBox("Could not allocate the circle boundary.");
            return;
        }
        int i, valid = 1;
        for (i = 0; i < count; i++)
        {
            LPoint center = LCircle_GetCenter(circles[i]);
            double radius = (double)LCircle_GetRadius(circles[i]) + distance;
            if (radius <= 0 || fabs((double)center.x) + radius > WORLD_MAX ||
                fabs((double)center.y) + radius > WORLD_MAX)
            {
                valid = 0;
                break;
            }
            disks[i].center = OutlinePoint(center.x, center.y);
            disks[i].radius = (LCoord)radius;
        }
        free(circles);
        if (!valid)
        {
            free(disks);
            LDialog_AlertBox("A grown circle exceeds the layout coordinate range.");
            return;
        }

        LLayer layer = PickOutputLayer(cell);
        if (layer == NULL)
        {
            free(disks);
            return;
        }

        BoundaryPieces pieces = {0};
        for (i = 0; i < count && valid; i++)
        {
            LPoint center = LPoint_Set((LCoord)disks[i].center.x, (LCoord)disks[i].center.y);
            valid = RecordBoundaryPiece(cell, &pieces, LCircle_New(cell, layer, center, disks[i].radius));
        }

        int patches = 0, openGaps = 0;
        if (valid)
            valid = AddBoundaryFilletPatches(cell, layer, &pieces, disks, count, smoothing, &patches, &openGaps);
        free(disks);

        /* Union the temporary disks and patches. The source circles never enter
           the Boolean operation. Disconnected components and holes are retained. */
        if (valid && pieces.count > 1)
            valid = LCell_BooleanOperation(cell, LBoolOp_OR, 0, pieces.objects, pieces.count,
                                           NULL, 0, layer, LFALSE) == LStatusOK;
        if (!valid || pieces.count > 1)
        {
            unsigned int piece;
            for (piece = 0; piece < pieces.count; piece++)
                LObject_Delete(cell, pieces.objects[piece]);
        }
        free(pieces.objects);
        LDisplay_Refresh();

        if (!valid)
            LDialog_AlertBox("Could not create the arbitrary circle boundary.");
        else if (openGaps > 0)
        {
            char message[150];
            snprintf(message, sizeof(message),
                     "Added %d tangent arcs. Left %d nearby gaps open for manual editing.",
                     patches, openGaps);
            LDialog_AlertBox(message);
        }
    }

    void DrawRegularBoundary(void)
    {
        LCell cell = LCell_GetVisible();
        if (cell == NULL)
            return;
        int count;
        LObject *objects = ReadBoundaryCircleSelection(&count);
        if (objects == NULL || count < 3)
        {
            free(objects);
            LDialog_AlertBox("Select at least three boundary circles.");
            return;
        }

        const char *types[] = {"Circular", "Rounded hexagonal"};
        int type = LDialog_PickList("Regular boundary shape", types, 2, 0);
        if (type >= 0 && type < 2)
        {
            LFile file = LCell_GetFile(cell);
            LDialogItem fields[] = {{"Inner distance (um)", "3.9"},
                                    {"Outer distance (um)", "2.3"},
                                    {"Reference radius (um)", ""},
                                    {"Draw helper circles (0 or 1)", "0"},
                                    {"Corner radius (um), -1 = auto", "-1"}};
            snprintf(fields[2].value, sizeof(fields[2].value), "%.9g",
                     LFile_IntUtoMicrons(file, LCircle_GetRadius(objects[0])));
            if (LDialog_MultiLineInputBox("Regular boundary parameters", fields, type == 0 ? 4 : 5))
            {
                LCoord inner, outer, reference, corner = -1;
                int drawHelpers = strcmp(fields[3].value, "1") == 0;
                if (!drawHelpers && strcmp(fields[3].value, "0") != 0)
                    LDialog_AlertBox("Enter 0 or 1 for Draw helper circles.");
                else if (!ReadLayoutDistance(file, fields[0].value, &inner) ||
                         !ReadLayoutDistance(file, fields[1].value, &outer) ||
                         !ReadLayoutDistance(file, fields[2].value, &reference) || reference == 0 ||
                         (type == 1 && strcmp(fields[4].value, "-1") != 0 &&
                          !ReadLayoutDistance(file, fields[4].value, &corner)))
                {
                    LDialog_AlertBox("Enter valid distances and a positive reference radius.");
                }
                else
                {
                    LLayer layer = PickOutputLayer(cell);
                    if (layer != NULL)
                    {
                        LPoint *helperCenters = drawHelpers ? malloc((size_t)count * sizeof(*helperCenters)) : NULL;
                        if (drawHelpers && helperCenters == NULL)
                            LDialog_AlertBox("Could not allocate helper circles. Drawing the boundary only.");
                        /* A circle has zero straight-sided core: its corner radius
                           equals the reference radius, before adding each offset. */
                        OrderRegularBoundary(layer, objects, count, inner, outer, reference,
                                             type == 0 ? reference : corner, helperCenters);
                        free(helperCenters);
                        LSelection_DeselectAll();
                        LDisplay_Refresh();
                    }
                }
            }
        }
        free(objects);
    }

    void OrderRegularBoundary(LLayer outputLayer, LObject * objects, int objectNum, long innerDistance, long outerDistance, long referenceRadius, long RoundRadius, LPoint *helperCenters)
    {

        // put the left bottom circle to the first
        int i;
        for (i = 1; i < objectNum; i++)
        {
            LPoint center1 = LCircle_GetCenter(objects[0]);
            LPoint center2 = LCircle_GetCenter(objects[i]);
            if (center1.x > center2.x || (center1.x == center2.x && center1.y > center2.y))
            {
                LObject temp = objects[0];
                objects[0] = objects[i];
                objects[i] = temp;
            }
        }
        // get the minimun circle distance
        double minDistance = WORLD_MAX;
        for (i = 1; i < objectNum; i++)
        {
            LPoint center1 = LCircle_GetCenter(objects[0]);
            LPoint center2 = LCircle_GetCenter(objects[i]);
            double distance = DistanceBetweenPoints(center1, center2);
            if (distance < minDistance)
            {
                minDistance = distance;
            }
        }

        double search_max_radius = minDistance + 100;
        double search_min_radius = minDistance - 100;

        //  create a new array to store the ordered circles
        LObject *orderedObjects = (LObject *)malloc(objectNum * sizeof(LObject));
        if (!orderedObjects)
        {
            LDialog_AlertBox("Could not allocate the circle order.");
            return;
        }
        orderedObjects[0] = objects[0];
        int orderedObjectNum = 1;
        bool findSatus = FindNextBoundaryCircle(orderedObjects, orderedObjectNum, objects, objectNum, search_max_radius, search_min_radius);
        if (findSatus)
            CreateRegularContour(outputLayer, orderedObjects, objectNum, innerDistance, outerDistance,
                                        referenceRadius, (long)minDistance, RoundRadius, helperCenters);
        else
            LDialog_MsgBox("Order Fail");
        free(orderedObjects);
    }

    /* A rounded hexagon is a regular hexagon of apothem 'core' plus a disk.
       Its common normal with another one is the normal of their Minkowski
       sum. A radial cut through the two centers is generally NOT tangent. */
    typedef struct
    {
        DPoint point, normal;
    } BoundaryContact;

    typedef struct
    {
        DPoint center;
        BoundaryContact from, to;
    } BoundaryBridge;

    double BoundaryContactError(DPoint base, DPoint helper, double core, double radius,
                           double innerCore, double innerRadius, BoundaryContact *contact)
    {
        DPoint d = OutlineSubtract(helper, base);
        double sector = M_PI / 3;
        double angle = round(atan2(d.y, d.x) / sector) * sector;
        DPoint u = OutlinePoint(cos(angle), sin(angle));
        double half = core / sqrt(3.0);
        double t = fmax(-half, fmin(half, OutlineCross(u, d)));
        DPoint foot = OutlinePoint(core * u.x - t * u.y, core * u.y + t * u.x);
        DPoint v = OutlineSubtract(d, foot);
        double len = hypot(v.x, v.y);
        double share = core > 0 ? innerCore / core : 0;
        contact->normal = len > 0 ? OutlinePoint(v.x / len, v.y / len) : u;
        contact->point = OutlinePoint(base.x + share * foot.x + innerRadius * contact->normal.x,
                                      base.y + share * foot.y + innerRadius * contact->normal.y);
        return len - radius;
    }

    /* Intersect the two expanded hexagons on the exterior side of the
       chord. Solve both contact equations before rounding any coordinates. */
    int FitBoundaryBridge(DPoint a, DPoint b, double side, double innerCore, double outerCore,
                     double innerRadius, double outerRadius, BoundaryBridge *bridge)
    {
        DPoint d = OutlineSubtract(b, a);
        double length = hypot(d.x, d.y);
        double core = innerCore + outerCore, radius = innerRadius + outerRadius;
        double reach = core + radius;
        if (length <= 0 || length >= 2 * (core * 2 / sqrt(3.0) + radius))
            return 0;
        double h = sqrt(fmax(0, reach * reach - length * length / 4));
        /* For two circles the exterior intersection is exact. The hexagonal
           case uses it as an initial estimate for the contact equations. */
        double offset = side * (core == 0 ? h : fmax(h, 0.1 * reach)) / length;
        DPoint p = OutlinePoint((a.x + b.x) / 2 + offset * d.y, (a.y + b.y) / 2 - offset * d.x);
        if (core == 0)
        {
            bridge->center = p;
            BoundaryContactError(a, p, 0, radius, 0, innerRadius, &bridge->from);
            BoundaryContactError(b, p, 0, radius, 0, innerRadius, &bridge->to);
            return 1;
        }
        int i;
        for (i = 0; i < 16; i++)
        {
            double e = BoundaryContactError(a, p, core, radius, innerCore, innerRadius, &bridge->from);
            double f = BoundaryContactError(b, p, core, radius, innerCore, innerRadius, &bridge->to);
            DPoint u = bridge->from.normal, v = bridge->to.normal;
            double det = OutlineCross(u, v);
            if (fabs(det) < 1e-10 || side * OutlineCross(d, OutlineSubtract(p, a)) >= 0)
                return 0;
            if (fmax(fabs(e), fabs(f)) < 1e-6)
            {
                bridge->center = p;
                return 1;
            }
            p.x -= (e * v.y - f * u.y) / det;
            p.y -= (f * u.x - e * v.x) / det;
        }
        return 0;
    }

    /* Walk the normal angles, reflecting clockwise sweeps into increasing
       order. Sector boundaries supply the exact endpoints of straight faces. */
    int AppendBoundarySpan(LayoutOutline *outline, DPoint center, double core, double radius,
                      BoundaryContact start, BoundaryContact end, double side, double sign, double spacing)
    {
        double sector = M_PI / 3;
        double first = atan2(side * sign * start.normal.y, sign * start.normal.x);
        double last = atan2(side * sign * end.normal.y, sign * end.normal.x);
        if (last < first - 1e-9)
            last += 2 * M_PI;
        if (!OutlineAppend(outline, start.point))
            return 0;
        /* A circle has no face boundaries. Sample the complete sweep once,
           keeping the exact shared contacts at both ends, including closure. */
        if (core == 0)
        {
            double chord = fmax(spacing, sqrt(2 * radius));
            int segments = (int)ceil(radius * (last - first) / chord);
            int j;
            for (j = 1; j < segments; j++)
                if (!OutlineAppend(outline, OutlineArcPoint(center, radius, side * (first + (last - first) * j / segments))))
                    return 0;
            return OutlineAppend(outline, end.point);
        }
        int k;
        for (k = (int)floor(first / sector); k * sector < last; k++)
        {
            double lo = fmax(first, k * sector), hi = fmin(last, (k + 1) * sector);
            if (hi - lo < 1e-9)
                continue;
            DPoint c = OutlineArcPoint(center, 2 * core / sqrt(3.0), side * (k + 0.5) * sector);
            /* Limit sagitta to about a quarter of a grid unit. */
            double chord = fmax(spacing, sqrt(2 * radius));
            int n = (int)ceil(radius * (hi - lo) / chord);
            int j;
            for (j = 0; j <= n; j++)
                if (!OutlineAppend(outline, OutlineArcPoint(c, radius, side * (lo + (hi - lo) * j / n))))
                    return 0;
        }
        return OutlineAppend(outline, end.point);
    }

    int BuildRegularContour(DPoint *centers, int count, double inner, double outer,
                        double innerRadius, double outerRadius, double pitch,
                        double spacing, BoundaryBridge *bridges, LayoutOutline *outline)
    {
        double area = 0, a = inner - innerRadius, b = outer - outerRadius;
        int i, used = 0;
        if (count < 3 || a < 0 || b < 0 || innerRadius <= 0 || outerRadius <= 0)
            return 0;
        for (i = 1; i < count - 1; i++)
            area += OutlineCross(OutlineSubtract(centers[i], centers[0]), OutlineSubtract(centers[i+1], centers[0]));
        double side = area > 0 ? 1 : -1;
        /* Consecutive helpers that nearly coincide mark an inset lattice
           site. Bridge its two neighbors, including across the array seam. */
        for (i = 0; i < count; i++)
            if (!FitBoundaryBridge(centers[i], centers[(i+1)%count], side, a, b, innerRadius, outerRadius, &bridges[i]))
                return 0;
        for (i = 0; i < count; i++)
            if (OutlineDistance(bridges[(i+count-1)%count].center, bridges[i].center) >= 0.9 * pitch)
                centers[used++] = centers[i];
        if (used < 3)
            return 0;
        if (used != count)
            for (i = 0; i < used; i++)
                if (!FitBoundaryBridge(centers[i], centers[(i+1)%used], side, a, b, innerRadius, outerRadius, &bridges[i]))
                    return 0;
        for (i = 0; i < used; i++)
        {
            BoundaryBridge prev = bridges[(i+used-1)%used], next = bridges[i];
            if (!AppendBoundarySpan(outline, centers[i], a, innerRadius, prev.to, next.from, side, 1, spacing) ||
                !AppendBoundarySpan(outline, next.center, b, outerRadius, next.from, next.to, -side, -1, spacing))
                return 0;
        }
        CloseLayoutOutline(outline);
        int n = 0;
        for (i = 0; i < outline->count; i++)
        {
            DPoint q = OutlinePoint(round(outline->points[i].x), round(outline->points[i].y));
            if (fabs(q.x) > WORLD_MAX || fabs(q.y) > WORLD_MAX)
                return 0;
            if (!n || OutlineDistance(q, outline->points[n-1]) >= spacing)
                outline->points[n++] = q;
        }
        while (n > 1 && OutlineDistance(outline->points[n-1], outline->points[0]) < spacing)
            n--;
        outline->count = n;
        return n >= 3 ? used : 0;
    }

    void CreateRegularContour(LLayer layer, LObject *objects, int count, long innerDistance,
                                     long outerDistance, long reference, long pitch, long corner, LPoint *helpers)
    {
        LCell cell = LCell_GetVisible();
        double inner = (double)reference + innerDistance, outer = (double)reference + outerDistance;
        double ri = (double)corner + innerDistance, ro = (double)corner + outerDistance;
        double spacing = 0.01 / LFile_IntUtoMicrons(LCell_GetFile(cell), 1);
        if (corner > reference)
        {
            LDialog_AlertBox("Corner radius cannot exceed the reference radius.");
            return;
        }
        LayoutOutline outline = {0};
        DPoint *centers = malloc(count * sizeof(*centers));
        BoundaryBridge *bridges = malloc(count * sizeof(*bridges));
        LPoint *points = NULL;
        int i, used = 0;
        if (centers && bridges)
        {
            for (i = 0; i < count; i++)
            {
                LPoint p = LCircle_GetCenter(objects[i]);
                centers[i] = OutlinePoint(p.x, p.y);
            }
            used = BuildRegularContour(centers, count, inner, outer, ri > 0 ? ri : inner / 3.7,
                                   ro > 0 ? ro : outer / 3.7, pitch, spacing, bridges, &outline);
            if (used)
                points = malloc(outline.count * sizeof(*points));
        }
        if (points)
        {
            for (i = 0; i < outline.count; i++)
                points[i] = LPoint_Set((LCoord)outline.points[i].x, (LCoord)outline.points[i].y);
            if (helpers)
                for (i = 0; i < used; i++)
                    helpers[i] = LPoint_Set((LCoord)round(bridges[i].center.x), (LCoord)round(bridges[i].center.y));
            if (LPolygon_New(cell, layer, points, outline.count) != NULL)
                PublishBoundaryHelpers(cell, helpers, used, reference);
            else
                LDialog_AlertBox("Could not create the regular boundary.");
        }
        else
            LDialog_AlertBox(centers && bridges && !used ? "Cannot fit a tangent boundary. Check pitch and distances."
                                                        : "Could not allocate the boundary polygon.");
        free(points);
        free(centers);
        free(bridges);
        FreeLayoutOutline(&outline);
    }

    double CalculateVectorAngleCosine(LPoint point1, LPoint point2)
    {
        double x1 = point1.x * 1.0;
        double y1 = point1.y * 1.0;
        double x2 = point2.x * 1.0;
        double y2 = point2.y * 1.0;
        double theta = (x1 * x2 + y1 * y2) / (sqrt(x1 * x1 + y1 * y1) * sqrt(x2 * x2 + y2 * y2));
        return theta;
    }

    DEFINE_UNDOABLE_MACRO(UndoableDrawTangentRing, DrawTangentRing, "Draw Tangent Ring")
    DEFINE_UNDOABLE_MACRO(UndoableDrawRegularBoundary, DrawRegularBoundary, "Draw Regular Boundary")
    DEFINE_UNDOABLE_MACRO(UndoableDrawArbitraryCircleBoundary, DrawArbitraryCircleBoundary, "Draw Arbitrary Circle Boundary")

#include "Ledit_CircleFit.h"
#include "Ledit_Fillet.h"
#include "Ledit_ExperimentalAH.h"
#include "Ledit_P2Bar.h"

    void RegisterContourMacros(void)
    {
        LMacro_Register("Build_AH_Quarter", "BuildAHQuarter");
        LMacro_Register("Build_P2_BAR", "BuildP2Bar");
        LMacro_Register("Draw_Tangent_Ring", "UndoableDrawTangentRing");
        LMacro_Register("Select_Boundary_Circles", "SelectBoundaryCircles");
        LMacro_Register("Draw_Regular_Boundary", "UndoableDrawRegularBoundary");
        LMacro_Register("Draw_Arbitrary_Circle_Boundary", "UndoableDrawArbitraryCircleBoundary");
    }
} /* End of ContourMacros. */

RegisterContourMacros();
