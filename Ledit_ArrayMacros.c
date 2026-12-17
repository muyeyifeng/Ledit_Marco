/*
 * Copy, rotate, and mirror layout objects and place them in linear, circular, or hexagonal arrays.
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

module ArrayMacros
{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ldata.h" /* Main UPI header. */
#include "Ledit_MacroUndo.h"
#include "Ledit_OutputLayer.h"
#include "Ledit_Outline.h"
#include "Ledit_FillBoundary.h"

	void MirrorSelectionAcrossLine(void);
	LObject MirrorRectangle(LLayer outputLayer, LObject selectRect, LPoint mirrorPoint, double rad);
	LObject MirrorCircle(LLayer outputLayer, LObject selectCircle, LPoint mirrorPoint, double rad);
	LObject MirrorPolygon(LLayer outputLayer, LObject selectPolygon, LPoint mirrorPoint, double rad);
	LObject MirrorTorus(LLayer outputLayer, LObject selectTorus, LPoint mirrorPoint, double rad);
	LObject MirrorPie(LLayer outputLayer, LObject selectPie, LPoint mirrorPoint, double rad);
	LObject MirrorObject(LLayer outputLayer, LObject selectedObject, LPoint mirrorPoint, double rad, int keep);
	void RotateSelectionAboutPoint(void);
	LObject RotateRectangle(LLayer outputLayer, LObject selectRect, LPoint rotateCenter, double rad);
	LObject RotateCircle(LLayer outputLayer, LObject selectCircle, LPoint rotateCenter, double rad);
	LObject RotatePolygon(LLayer outputLayer, LObject selectPolygon, LPoint rotateCenter, double rad);
	LObject RotateTorus(LLayer outputLayer, LObject selectTorus, LPoint rotateCenter, double rad);
	LObject RotatePie(LLayer outputLayer, LObject selectPie, LPoint rotateCenter, double rad);
	LObject RotateObject(LLayer outputLayer, LObject selectedObject, LPoint rotateCenter, double rad, int keep);
	void CreateRingArrayByAngle(void);
	void CreateRingArrayBySpacing(void);
	void FillShapeWithConcentricRings(void);
	void FillShapeWithHexagonalArray(void);
	int CountSelectedObjects(LSelection selection);
	void CreateLinearArrayByEdgeSpacing(void);
	void CopySelectionByEdgeSpacing(LCell cell, OutputLayerChoice *output, int arrayNumber, long distance, double deg);
	int CalculateEdgeSpacingOffset(LObject selectedObject, long distance, double rad, double *offset);
	void CreateLinearArrayByOffset(void);
	void CopySelectionByOffset(LCell cell, OutputLayerChoice *output, int arrayNumber, double xOffset, double yOffset);
	LObject CopyRectangle(LLayer outputLayer, LObject originObject, long xOffset, long yOffset);
	LObject CopyCircle(LLayer outputLayer, LObject originObject, long xOffset, long yOffset);
	LObject CopyPolygon(LLayer outputLayer, LObject originObject, long xOffset, long yOffset);
	LObject CopyTorus(LLayer outputLayer, LObject originObject, long xOffset, long yOffset);
	LObject CopyPie(LLayer outputLayer, LObject originObject, long xOffset, long yOffset);
	LObject CopyObject(LLayer outputLayer, LObject selectedObject, long xOffset, long yOffset);
	void AccumulateObjectBounds(LObject selectedObject, long *box);
	double CalculatePolarAngle(LPoint p1, LPoint p2);
	LPoint RotatePoint(LPoint p1, LPoint p2, double rad);
	LPoint ReflectPointAcrossLine(LPoint p, LPoint linePoint, double rad);
	void CopySelectionByRadialOffset(void);
	void CopySelectionToRadius(void);
	void RegisterArrayMacros(void);

	/* Instances have no output layer. Copies retain their master, transform
	   and array definition. Rotating an array lattice is not a translation. */
	static int CopyPlacedInstance(LCell cell, LInstance inst, double dx, double dy,
	                              double angle, int mode)
	{
		if (!inst || !LInstance_GetCell(inst) || LInstance_GetLock(inst))
			return 0;
		LTransform_Ex99 t = LInstance_GetTransform_Ex99(inst);
		LPoint repeat = LInstance_GetRepeatCount(inst);
		double x = t.translation.x + dx, y = t.translation.y + dy;
		if (mode)
		{
			if (repeat.x > 1 || repeat.y > 1 || !isfinite(angle))
				return 0;
			double a = mode == 2 ? 2*angle : angle;
			double u = t.translation.x - dx, v = t.translation.y - dy;
			if (mode == 2)
				v = -v;
			x = dx + u*cos(a) - v*sin(a);
			y = dy + u*sin(a) + v*cos(a);
			double degrees = fabs(t.orientation);
			int reflected = t.orientation < 0;
			if (mode == 2)
			{
				degrees = -degrees;
				reflected = !reflected;
			}
			degrees = fmod(degrees + a*180/M_PI, 360);
			if (degrees < 0)
				degrees += 360;
			t.orientation = (float)(reflected ? (degrees == 0 ? -360 : -degrees) : degrees);
		}
		if (!isfinite(x) || !isfinite(y) || fabs(x) > WORLD_MAX || fabs(y) > WORLD_MAX)
			return 0;
		t.translation = LPoint_Set((long)round(x), (long)round(y));
		return CreateTrackedInstance(cell, inst, t, LInstance_GetDelta(inst));
	}

	static int ChoosePlacementOutput(LCell cell, OutputLayerChoice *output)
	{
		LSelection sel;
		for (sel = LSelection_GetList(); sel; sel = LSelection_GetNext(sel))
		{
			LObject obj = LSelection_GetObject(sel);
			if (obj && LObject_GetShape(obj) != LObjInstance)
				return ChooseLayerWithDefault(cell, 1, 1, output);
		}
		memset(output, 0, sizeof(*output));
		return LSelection_GetList() != NULL;
	}

	void MirrorSelectionAcrossLine(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem Dialog_Items[4] = {{"Mirror Center X Coordinate (um)", "0"},
									   {"Mirror Center Y Coordinate (um)", "0"},
									   {"Mirror Degree (0-180)", "0"},
									   {"Keep Original Objects (1 = yes, 0 = no)", "1"}};
		long xcoord;
		long ycoord;
		double rotate;
		int keep;
		if (LDialog_MultiLineInputBox("Mirror Objects By Point And Rad", Dialog_Items, 4))
		{
			xcoord = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value)); // get the xcoord
			ycoord = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[1].value)); // get the ycoord
			rotate = atof(Dialog_Items[2].value);				 // get the rotate
			keep = atoi(Dialog_Items[3].value);					 // get the keep
		}
		else
		{
			return;
		}
		double rad = rotate * M_PI / 180;
		int counter = 0;
		int failedInstances = 0;
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (!selectedObject)
				continue;
			if (LObject_GetShape(selectedObject) == LObjInstance)
			{
				if (!CopyPlacedInstance(cell, LObject_GetInstance(selectedObject), xcoord, ycoord, rad, 2))
					failedInstances++;
				continue;
			}
			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, selectedObject);
			if (outputLayer == NULL)
				continue;

			LPoint mirrorPoint = LPoint_Set(xcoord, ycoord);
			MirrorObject(outputLayer, selectedObject, mirrorPoint, rad, keep);
			counter++;
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (failedInstances) LDialog_AlertBox("Some instances were locked, unsupported or could not be copied.");
	}

	LObject MirrorRectangle(LLayer outputLayer, LObject selectRect, LPoint mirrorPoint, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LRect rect = LBox_GetRect(selectRect);
		LPoint p1 = LPoint_Set(rect.x0, rect.y0);
		LPoint p2 = LPoint_Set(rect.x0, rect.y1);
		LPoint p3 = LPoint_Set(rect.x1, rect.y1);
		LPoint p4 = LPoint_Set(rect.x1, rect.y0);
		LPoint points[4];
		points[0] = ReflectPointAcrossLine(p1, mirrorPoint, rad);
		points[1] = ReflectPointAcrossLine(p2, mirrorPoint, rad);
		points[2] = ReflectPointAcrossLine(p3, mirrorPoint, rad);
		points[3] = ReflectPointAcrossLine(p4, mirrorPoint, rad);
		return LPolygon_New(Cell_Now, outputLayer, points, 4);
	}

	LObject MirrorCircle(LLayer outputLayer, LObject selectCircle, LPoint mirrorPoint, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPoint center = LCircle_GetCenter(selectCircle);
		LCoord r = LCircle_GetRadius(selectCircle);

		LPoint newPoint = ReflectPointAcrossLine(center, mirrorPoint, rad);

		return LCircle_New(Cell_Now, outputLayer, newPoint, r);
	}

	LObject MirrorPolygon(LLayer outputLayer, LObject selectPolygon, LPoint mirrorPoint, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LVertex vertex = LObject_GetVertexList(selectPolygon);
		long cnt = LVertex_GetCount(selectPolygon);
		LPoint *points;
		points = (LPoint *)malloc((cnt) * sizeof(LPoint));
		int j = 0;
		while (vertex != NULL)
		{
			LPoint point = LVertex_GetPoint(vertex);
			LPoint newPoint = ReflectPointAcrossLine(point, mirrorPoint, rad);
			points[j] = newPoint;
			j++;
			vertex = LVertex_GetNext(vertex);
		}
		return LPolygon_New(Cell_Now, outputLayer, points, cnt);
	}

	LObject MirrorTorus(LLayer outputLayer, LObject selectTorus, LPoint mirrorPoint, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LTorusParams tParams;
		LStatus lStatus = LTorus_GetParams(selectTorus, &tParams);
		if (lStatus == 0)
		{
			/* Define parameters for a torus */
			LTorusParams _tParams;

			LPoint newPoint = ReflectPointAcrossLine(tParams.ptCenter, mirrorPoint, rad);

			_tParams.ptCenter = newPoint;
			_tParams.nInnerRadius = tParams.nInnerRadius;
			_tParams.nOuterRadius = tParams.nOuterRadius;

			double angle = tParams.dStopAngle - tParams.dStartAngle;
			angle = angle < 0 ? 2 * 180 + angle : angle;

			double startAngle = tParams.dStartAngle > 180 ? tParams.dStartAngle - 2 * 180 : tParams.dStartAngle;

			_tParams.dStartAngle = 2 * rad * 180 / M_PI - startAngle - angle;
			_tParams.dStopAngle = 2 * rad * 180 / M_PI - startAngle;
			return LTorus_CreateNew(Cell_Now, outputLayer, &_tParams);
		}
		return NULL;
	}

	LObject MirrorPie(LLayer outputLayer, LObject selectPie, LPoint mirrorPoint, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPieParams pParams;
		LStatus lStatus = LPie_GetParams(selectPie, &pParams);
		if (lStatus == 0)
		{
			LPieParams _pParams;
			LPoint newPoint = ReflectPointAcrossLine(pParams.ptCenter, mirrorPoint, rad);

			_pParams.ptCenter = newPoint;
			_pParams.nRadius = pParams.nRadius;

			double angle = pParams.dStopAngle - pParams.dStartAngle;
			angle = angle < 0 ? 2 * 180 + angle : angle;

			double startAngle = pParams.dStartAngle > 180 ? pParams.dStartAngle - 2 * 180 : pParams.dStartAngle;

			_pParams.dStartAngle = 2 * rad * 180 / M_PI - startAngle - angle;
			_pParams.dStopAngle = 2 * rad * 180 / M_PI - startAngle;
			return LPie_CreateNew(Cell_Now, outputLayer, &_pParams);
		}
		return NULL;
	}

	LObject MirrorObject(LLayer outputLayer, LObject selectedObject, LPoint mirrorPoint, double rad, int keep)
	{
		LShapeType selectedShapeType = LObject_GetShape(selectedObject);

		switch (selectedShapeType)
		{
		case 0: // LBox
		{
			return MirrorRectangle(outputLayer, selectedObject, mirrorPoint, rad);
		}
		case 1: // LCircle
		{
			return MirrorCircle(outputLayer, selectedObject, mirrorPoint, rad);
		}
		case 3: // LPolygon
		{
			return MirrorPolygon(outputLayer, selectedObject, mirrorPoint, rad);
		}
		case 4: // LTorus
		{
			return MirrorTorus(outputLayer, selectedObject, mirrorPoint, rad);
		}
		case 5: // LPie
		{
			return MirrorPie(outputLayer, selectedObject, mirrorPoint, rad);
		}
		default:
			return NULL;
		}
		LCell Cell_Now = LCell_GetVisible();
		if (keep != 1)
			DeleteMacroObject(Cell_Now, selectedObject);
	}

	void RotateSelectionAboutPoint(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem Dialog_Items[4] = {{"Rotate Center X Coordinate (um)", "0"},
									   {"Rotate Center Y Coordinate (um)", "0"},
									   {"Rotate degree (0-360)", "0"},
									   {"Keep Original Objects (1 = yes, 0 = no)", "1"}};
		long xcoord;
		long ycoord;
		double rotate;
		int keep;
		if (LDialog_MultiLineInputBox("Rotate Objects By Point", Dialog_Items, 4))
		{
			xcoord = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value)); // get the xcoord
			ycoord = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[1].value)); // get the ycoord
			rotate = atof(Dialog_Items[2].value);				 // get the rotate
			keep = atoi(Dialog_Items[3].value);					 // get the rotate
		}
		else
		{
			return;
		}
		double rad = rotate * M_PI / 180;

		int counter = 0;
		int failedInstances = 0;
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (!selectedObject)
				continue;
			if (LObject_GetShape(selectedObject) == LObjInstance)
			{
				if (!CopyPlacedInstance(cell, LObject_GetInstance(selectedObject), xcoord, ycoord, rad, 1))
					failedInstances++;
				continue;
			}
			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, selectedObject);
			if (outputLayer == NULL)
				continue;

			LPoint rotateCenter = LPoint_Set(xcoord, ycoord);
			RotateObject(outputLayer, selectedObject, rotateCenter, rad, keep);
			counter++;
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (failedInstances) LDialog_AlertBox("Some instances were locked, unsupported or could not be copied.");
	}

	LObject RotateRectangle(LLayer outputLayer, LObject selectRect, LPoint rotateCenter, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LRect rect = LBox_GetRect(selectRect);

		LPoint p1 = LPoint_Set(rect.x0, rect.y0);
		LPoint p2 = LPoint_Set(rect.x0, rect.y1);
		LPoint p3 = LPoint_Set(rect.x1, rect.y1);
		LPoint p4 = LPoint_Set(rect.x1, rect.y0);
		LPoint points[4];
		points[0] = RotatePoint(p1, rotateCenter, rad);
		points[1] = RotatePoint(p2, rotateCenter, rad);
		points[2] = RotatePoint(p3, rotateCenter, rad);
		points[3] = RotatePoint(p4, rotateCenter, rad);
		return LPolygon_New(Cell_Now, outputLayer, points, 4);
	}

	LObject RotateCircle(LLayer outputLayer, LObject selectCircle, LPoint rotateCenter, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPoint center = LCircle_GetCenter(selectCircle);
		LCoord r = LCircle_GetRadius(selectCircle);

		LPoint newPoint = RotatePoint(center, rotateCenter, rad);

		return LCircle_New(Cell_Now, outputLayer, newPoint, r);
	}

	LObject RotatePolygon(LLayer outputLayer, LObject selectPolygon, LPoint rotateCenter, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LVertex vertex = LObject_GetVertexList(selectPolygon);
		long cnt = LVertex_GetCount(selectPolygon);
		LPoint *points;
		points = (LPoint *)malloc((cnt) * sizeof(LPoint));
		int j = 0;
		while (vertex != NULL)
		{
			LPoint point = LVertex_GetPoint(vertex);
			LPoint newPoint = RotatePoint(point, rotateCenter, rad);

			points[j] = newPoint;
			j++;
			vertex = LVertex_GetNext(vertex);
		}
		return LPolygon_New(Cell_Now, outputLayer, points, cnt);
	}

	LObject RotateTorus(LLayer outputLayer, LObject selectTorus, LPoint rotateCenter, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LTorusParams tParams;
		LStatus lStatus = LTorus_GetParams(selectTorus, &tParams);
		if (lStatus == 0)
		{
			/* Define parameters for a torus */
			LTorusParams _tParams;

			LPoint newPoint = RotatePoint(tParams.ptCenter, rotateCenter, rad);

			_tParams.ptCenter = newPoint;
			_tParams.nInnerRadius = tParams.nInnerRadius;
			_tParams.nOuterRadius = tParams.nOuterRadius;

			_tParams.dStartAngle = tParams.dStartAngle + rad * 180 / M_PI;
			_tParams.dStopAngle = tParams.dStopAngle + rad * 180 / M_PI;
			return LTorus_CreateNew(Cell_Now, outputLayer, &_tParams);
		}
		return NULL;
	}

	LObject RotatePie(LLayer outputLayer, LObject selectPie, LPoint rotateCenter, double rad)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPieParams pParams;
		LStatus lStatus = LPie_GetParams(selectPie, &pParams);
		if (lStatus == 0)
		{
			LPieParams _pParams;
			LPoint newPoint = RotatePoint(pParams.ptCenter, rotateCenter, rad);

			_pParams.ptCenter = newPoint;
			_pParams.nRadius = pParams.nRadius;

			_pParams.dStartAngle = pParams.dStartAngle + rad * 180 / M_PI;
			_pParams.dStopAngle = pParams.dStopAngle + rad * 180 / M_PI;
			return LPie_CreateNew(Cell_Now, outputLayer, &_pParams);
		}
		return NULL;
	}

	LObject RotateObject(LLayer outputLayer, LObject selectedObject, LPoint rotateCenter, double rad, int keep)
	{

		LShapeType selectedShapeType = LObject_GetShape(selectedObject);

		switch (selectedShapeType)
		{
		case 0: // LBox
		{
			return RotateRectangle(outputLayer, selectedObject, rotateCenter, rad);
		}
		case 1: // LCircle
		{
			return RotateCircle(outputLayer, selectedObject, rotateCenter, rad);
		}
		case 3: // LPolygon
		{
			return RotatePolygon(outputLayer, selectedObject, rotateCenter, rad);
		}
		case 4: // LTorus
		{
			return RotateTorus(outputLayer, selectedObject, rotateCenter, rad);
		}
		case 5: // LPie
		{
			return RotatePie(outputLayer, selectedObject, rotateCenter, rad);
		}
		default:
			return NULL;
		}

		LCell Cell_Now = LCell_GetVisible();
		if (keep != 1)
			DeleteMacroObject(Cell_Now, selectedObject);
	}

	/* Use the selected circle center as the origin of the polar array. */
	void CreateRingArrayByAngle(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;

		LSelection selection = LSelection_GetList();
		int selectedObjectNumber = CountSelectedObjects(selection);
		if (selectedObjectNumber != 1)
		{
			LDialog_AlertBox("Just Support 1 Object");
			return;
		}
		LObject object1 = LSelection_GetObject(selection);
		if (LObject_GetShape(object1) != 1)
		{
			LDialog_AlertBox("Just Support Circle Object Array");
			return;
		}

		LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, object1);
		if (outputLayer == NULL)
		{
			ReportSkippedOutputLayers(&output);
			return;
		}

		LDialogItem Dialog_Items[3] = {{"Array Degree Offset (0-360)", "0"},
									   {"Array Start Dimension deg (0-360)", "0"},
									   {"Ring Radius(um)", "1"}};
		double degOffset;
		double deg;
		long radius;
		if (LDialog_MultiLineInputBox("Array By Ring Set Rad", Dialog_Items, 3))
		{
			degOffset = atof(Dialog_Items[0].value);			 // get the distance
			deg = atof(Dialog_Items[1].value);					 // get the deg
			radius = (long)(atof(Dialog_Items[2].value) * 1000); // get the radius
		}
		else
		{
			return;
		}
		double rad = deg * M_PI / 180;

		LPoint center = LCircle_GetCenter(object1);
		LCoord r = LCircle_GetRadius(object1);
		// calculate how many circle in one ring
		double rad_offset = degOffset * M_PI / 180;
		int maxCircle = ceil(2 * M_PI / rad_offset);
		int j;
		for (j = 0; j < maxCircle; j++)
		{
			int yOffset = radius * sin(rad + rad_offset * j);
			int xOffset = radius * cos(rad + rad_offset * j);
			CopyObject(outputLayer, object1, xOffset, yOffset);
		}
		LDisplay_Refresh();
	}

	void CreateRingArrayBySpacing(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;

		LSelection selection = LSelection_GetList();
		int selectedObjectNumber = CountSelectedObjects(selection);
		if (selectedObjectNumber != 1)
		{
			LDialog_AlertBox("Just Support 1 Object");
			return;
		}
		LObject object1 = LSelection_GetObject(selection);
		if (LObject_GetShape(object1) != 1)
		{
			LDialog_AlertBox("Just Support Circle Object Array");
			return;
		}

		LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, object1);
		if (outputLayer == NULL)
		{
			ReportSkippedOutputLayers(&output);
			return;
		}

		LDialogItem Dialog_Items[4] = {{"Array Edge Distance(um)", "1"},
									   {"Array Start Dimension deg (0-360)", "0"},
									   {"Ring Radius(um)", "1"},
									   {"Adaptive Distance (1 = yes, 0 = no)", "1"}};
		long distance;
		double deg;
		long radius;
		int adapDis;
		if (LDialog_MultiLineInputBox("Array By Ring Set Distance", Dialog_Items, 4))
		{
			distance = (long)(atof(Dialog_Items[0].value) * 1000); // get the distance
			deg = atof(Dialog_Items[1].value);					   // get the deg
			radius = (long)(atof(Dialog_Items[2].value) * 1000);   // get the radius
			adapDis = atoi(Dialog_Items[3].value);				   // Adaptive Distance
		}
		else
		{
			return;
		}
		double rad = deg * M_PI / 180;

		LPoint center = LCircle_GetCenter(object1);
		LCoord r = LCircle_GetRadius(object1);
		if (2 * r + distance <= 0)
		{
			LDialog_AlertBox("Value of 'distance' error");
			return;
		}
		// calculate how many circle in one ring
		double radius_ring = radius;
		int maxCircle = 2 * M_PI * radius_ring / (2 * r + distance);
		double rad_offset = 2 * M_PI / maxCircle;
		if (adapDis != 1)
		{
			rad_offset = asin(2 * distance / M_PI);
			maxCircle = ceil(2 * M_PI / rad_offset);
		}
		int j;
		for (j = 0; j < maxCircle; j++)
		{
			int yOffset = radius * sin(rad + rad_offset * j);
			int xOffset = radius * cos(rad + rad_offset * j);
			CopyObject(outputLayer, object1, xOffset, yOffset);
		}
		LDisplay_Refresh();
	}

	/* Identify the seed by type. Area is meaningful only for two circles,
	   never for an instance wrapper. */
	static int GetFillPair(LObject a, LObject b, LObject *seed, LObject *boundary)
	{
		if (!a || !b)
			return 0;
		LShapeType first = LObject_GetShape(a), second = LObject_GetShape(b);
		if (first != LCircle && second != LCircle)
			return 0;
		if (first == LCircle && (second != LCircle || LCircle_GetRadius(a) <= LCircle_GetRadius(b)))
		{
			*seed = a;
			*boundary = b;
		}
		else
		{
			*seed = b;
			*boundary = a;
		}
		LShapeType type = LObject_GetShape(*boundary);
		return (type >= LBox && type <= LPie) || type == LObjInstance;
	}

	typedef struct
	{
		LCell cell;
		LLayer layer;
		LPoint seed;
		LCoord radius;
		double pitch;
		FillBoundary mask;
		unsigned long long created;
	} CircleFill;

	static int PlaceFillCircle(CircleFill *fill, double x, double y)
	{
		x = round(x);
		y = round(y);
		if (fabs(x) > WORLD_MAX - fill->radius || fabs(y) > WORLD_MAX - fill->radius)
			return 1;
		LPoint point = LPoint_Set((long)x, (long)y);
		if ((point.x == fill->seed.x && point.y == fill->seed.y) ||
		    !InsideFillBoundary(&fill->mask, point))
			return 1;
		if (!LCircle_New(fill->cell, fill->layer, point, fill->radius))
			return 0;
		fill->created++;
		return 1;
	}

	static int GenerateHexFill(CircleFill *fill, FillBounds box)
	{
		double rowPitch = fill->pitch * sqrt(3.0)/2;
		int64_t first = (int64_t)ceil((box.y0-fill->seed.y-0.5)/rowPitch);
		int64_t last = (int64_t)floor((box.y1-fill->seed.y+0.5)/rowPitch);
		int64_t row, column;
		for (row = first; row <= last; row++)
		{
			double y = fill->seed.y + row*rowPitch;
			double origin = fill->seed.x + (row%2 ? fill->pitch/2 : 0);
			int64_t left = (int64_t)ceil((box.x0-origin-0.5)/fill->pitch);
			int64_t right = (int64_t)floor((box.x1-origin+0.5)/fill->pitch);
			for (column = left; column <= right; column++)
				if (!PlaceFillCircle(fill, origin + column*fill->pitch, y))
					return 0;
		}
		return 1;
	}

	static int GenerateRingFill(CircleFill *fill, FillBounds box, double angle)
	{
		double x = fill->seed.x, y = fill->seed.y;
		double dx = fmax(fabs(box.x0-x),fabs(box.x1-x));
		double dy = fmax(fabs(box.y0-y),fabs(box.y1-y));
		double nearX = fmax(0,fmax(box.x0-x,x-box.x1));
		double nearY = fmax(0,fmax(box.y0-y,y-box.y1));
		int64_t first = (int64_t)fmax(1,ceil((hypot(nearX,nearY)-1)/fill->pitch));
		int64_t last = (int64_t)floor((hypot(dx,dy)+1)/fill->pitch);
		/* When the seed is outside a small distant instance, enumerate only
		   the angular interval subtended by a disk enclosing the mask. */
		double cx = (box.x0+box.x1)/2-x, cy = (box.y0+box.y1)/2-y;
		double reach = hypot(box.x1-box.x0,box.y1-box.y0)/2+1;
		double distance = hypot(cx,cy), direction = atan2(cy,cx)-angle;
		int64_t i,j;
		for (i = first; i <= last; i++)
		{
			double radius = i*fill->pitch;
			int64_t count = (int64_t)floor(2*M_PI*i);
			double increment = 2*M_PI/count;
			int64_t begin = 0, end = count-1;
			if (distance > reach)
			{
				double span = asin(reach/distance);
				begin = (int64_t)ceil((direction-span)/increment-1e-8);
				end = (int64_t)floor((direction+span)/increment+1e-8);
			}
			for (j = begin; j <= end; j++)
			{
				double theta = angle + ((j%count+count)%count)*increment;
				if (!PlaceFillCircle(fill, x + radius*cos(theta), y + radius*sin(theta)))
					return 0;
			}
		}
		return 1;
	}

	static void FillSelectedBoundary(int rings)
	{
		CircleFill fill = {0};
		fill.cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		LObject seed, boundary;
		if (!fill.cell || CountSelectedObjects(selection) != 2 ||
		    !GetFillPair(LSelection_GetObject(selection), LSelection_GetObject(LSelection_GetNext(selection)),
		                 &seed, &boundary))
		{
			LDialog_AlertBox("Select one seed circle and one closed shape or cell instance.");
			return;
		}
		LFile file = LCell_GetFile(fill.cell);
		fill.seed = LCircle_GetCenter(seed);
		fill.radius = LCircle_GetRadius(seed);
		if (!OpenFillBoundary(&fill.mask, boundary, file))
		{
			if (fill.mask.error)
				LDialog_AlertBox(fill.mask.error);
			ReleaseFillBoundary(&fill.mask);
			return;
		}

		OutputLayerChoice output;
		if (!ChooseOutputLayer(fill.cell, 1, &output))
			goto done;
		fill.layer = ResolveObjectOutputLayer(fill.cell, &output, seed);
		if (!fill.layer)
		{
			ReportSkippedOutputLayers(&output);
			goto done;
		}
		LDialogItem params[] = {{"Array Edge Distance(um)", "1"}, {"Start angle (deg)", "0"}};
		if (!LDialog_MultiLineInputBox(rings ? "Concentric fill" : "Hexagonal fill",params,rings ? 2 : 1))
			goto done;
		char *end;
		double gap = strtod(params[0].value,&end);
		if (end == params[0].value || *end || !isfinite(gap) || fabs(gap) > LFile_IntUtoMicrons(file,WORLD_MAX))
		{
			LDialog_AlertBox("Invalid edge spacing.");
			goto done;
		}
		fill.pitch = 2.0*fill.radius + LFile_MicronsToIntU(file,gap);
		double angle = rings ? strtod(params[1].value,&end) : 0;
		if (fill.pitch <= 0 || !isfinite(angle) || (rings && (end == params[1].value || *end)))
		{
			LDialog_AlertBox("Enter a valid angle and a positive center pitch.");
			goto done;
		}
		FillBounds box = fill.mask.root.bounds;
		box.x0 = fmax(-WORLD_MAX,box.x0);
		box.y0 = fmax(-WORLD_MAX,box.y0);
		box.x1 = fmin(WORLD_MAX,box.x1);
		box.y1 = fmin(WORLD_MAX,box.y1);
		if (box.x0 > box.x1 || box.y0 > box.y1)
		{
			LDialog_AlertBox("Boundary outside the design coordinate range.");
			goto done;
		}
		int ok = rings ? GenerateRingFill(&fill,box,fmod(angle,360)*M_PI/180) : GenerateHexFill(&fill,box);
		LDisplay_Refresh();
		if (!ok)
			LDialog_AlertBox("Circle creation stopped. Use Undo Last Macro to remove any partial result.");
		else if (!fill.created)
			LDialog_AlertBox("No additional circle centers inside this boundary at the chosen pitch.");
	done:
		ReleaseFillBoundary(&fill.mask);
	}

	void FillShapeWithConcentricRings(void) { FillSelectedBoundary(1); }
	void FillShapeWithHexagonalArray(void) { FillSelectedBoundary(0); }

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

	void CreateLinearArrayByEdgeSpacing(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem Dialog_Items[3] = {{"Array Edge Distance(um)", "1"},
									   {"Array Number", "2"},
									   {"Array Dimension deg (0-360)", "0"}};
		long distance;
		int arrayNumber;
		double deg;
		if (LDialog_MultiLineInputBox("Array By Edge Distance One Dimension", Dialog_Items, 3))
		{
			distance = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value)); // get the distance
			arrayNumber = atoi(Dialog_Items[1].value);			   // get the arrayNumber
			deg = atof(Dialog_Items[2].value);					   // get the deg
		}
		else
		{
			return;
		}

		if (arrayNumber > 1 && isfinite(deg))
		{
			CopySelectionByEdgeSpacing(cell, &output, arrayNumber, distance, deg);
		}

		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
	}

	void CopySelectionByEdgeSpacing(LCell cell, OutputLayerChoice *output, int arrayNumber, long distance, double deg)
	{

		int counter = 0, failures = 0;
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (!selectedObject)
				continue;
			if (LObject_GetShape(selectedObject) == LObjInstance)
			{
				LInstance inst = LObject_GetInstance(selectedObject);
				if (!inst) { failures++; continue; }
				LRect box = LInstance_GetMbb(inst);
				double angle = deg*M_PI/180, c = cos(angle), s = sin(angle);
				double pitch = fabs(c)*(box.x1-box.x0) + fabs(s)*(box.y1-box.y0) + distance;
				double xOffset = pitch*c, yOffset = pitch*s;
				int k;
				for (k = 1; k < arrayNumber; k++)
					if (!CopyPlacedInstance(cell, inst, k*xOffset, k*yOffset, 0, 0))
					{
						failures++;
						break;
					}
				continue;
			}
			LLayer outputLayer = ResolveObjectOutputLayer(cell, output, selectedObject);
			if (outputLayer == NULL)
				continue;
			double rad = deg * M_PI / 180; //
			double offset[2];
			if (CalculateEdgeSpacingOffset(selectedObject, distance, rad, offset) == 1)
			{
				double xOffset = offset[0]; //
				double yOffset = offset[1]; //
				int i;
				for (i = 1; i < arrayNumber; i++)
				{
					CopyObject(outputLayer, selectedObject, i * xOffset, i * yOffset);
				}
				counter++;
			}
		}
		if (failures) LDialog_AlertBox("Some instance arrays could not be completed.");
	}

	/* Convert an edge-to-edge gap to a translation along the requested direction. */
	int CalculateEdgeSpacingOffset(LObject selectedObject, long distance, double rad, double *offset)
	{
		LShapeType selectedShapeType = LObject_GetShape(selectedObject);
		// Function for selectedObject exmple get the left xcoord
		switch (selectedShapeType)
		{
		case 0: // LBox
		{
			return 0;
		}
		case 1: // LCircle
		{
			LCoord r = LCircle_GetRadius(selectedObject);
			offset[0] = (2 * r + distance) * cos(rad);
			offset[1] = (2 * r + distance) * sin(rad);
			return 1;
		}
		case 3: // LPolygon
		{
			return 0;
		}
		case 4: // LTorus
		{
			LTorusParams tParams;
			LStatus lStatus = LTorus_GetParams(selectedObject, &tParams);
			if (lStatus == 0)
			{
				offset[0] = (2 * tParams.nOuterRadius + distance) * cos(rad);
				offset[1] = (2 * tParams.nOuterRadius + distance) * sin(rad);
			}
			return 1;
		}
		case 5: // LPie
		{
			LPieParams pParams;
			LStatus lStatus = LPie_GetParams(selectedObject, &pParams);
			if (lStatus == 0)
			{
				offset[0] = (2 * pParams.nRadius + distance) * cos(rad);
				offset[1] = (2 * pParams.nRadius + distance) * sin(rad);
			}
			return 1;
		}
		default:
			return 0;
		}
		//
	}

	void CreateLinearArrayByOffset(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem Dialog_Items[3] = {{"Array Center Distance(um)", "1"},
									   {"Array Number", "2"},
									   {"Array Dimension deg (0-360)", "0"}};
		long distance;
		int arrayNumber;
		double deg;
		if (LDialog_MultiLineInputBox("Array By Offset One Dimension", Dialog_Items, 3))
		{
			distance = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value)); // get the distance
			arrayNumber = atoi(Dialog_Items[1].value);			   // get the arrayNumber
			deg = atof(Dialog_Items[2].value);					   // get the deg
		}
		else
		{
			return;
		}

		if (arrayNumber > 1 && isfinite(deg))
		{
			double rad = deg * M_PI / 180;
			double xOffset = distance * cos(rad);
			double yOffset = distance * sin(rad);
			CopySelectionByOffset(cell, &output, arrayNumber, xOffset, yOffset);
		}

		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
	}

	void CopySelectionByOffset(LCell cell, OutputLayerChoice *output, int arrayNumber, double xOffset, double yOffset)
	{
		int counter = 0, failures = 0;
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (!selectedObject)
				continue;
			if (LObject_GetShape(selectedObject) == LObjInstance)
			{
				LInstance inst = LObject_GetInstance(selectedObject);
				int k;
				for (k = 1; k < arrayNumber; k++)
					if (!CopyPlacedInstance(cell, inst, k*xOffset, k*yOffset, 0, 0))
					{
						failures++;
						break;
					}
				continue;
			}
			LLayer outputLayer = ResolveObjectOutputLayer(cell, output, selectedObject);
			if (outputLayer == NULL)
				continue;
			int i;
			for (i = 1; i < arrayNumber; i++)
			{
				CopyObject(outputLayer, selectedObject, (long)(i * xOffset), (long)(i * yOffset));
			}
			counter++;
		}
		if (failures) LDialog_AlertBox("Some instance arrays could not be completed.");
	}

	LObject CopyRectangle(LLayer outputLayer, LObject originObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LRect rect = LBox_GetRect(originObject);
		long rect_x0 = rect.x0 + xOffset;
		long rect_y0 = rect.y0 + yOffset;
		long rect_x1 = rect.x1 + xOffset;
		long rect_y1 = rect.y1 + yOffset;
		return LBox_New(Cell_Now, outputLayer, rect_x0, rect_y0, rect_x1, rect_y1);
	}

	LObject CopyCircle(LLayer outputLayer, LObject originObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPoint center = LCircle_GetCenter(originObject);
		LCoord r = LCircle_GetRadius(originObject);

		long center_x = center.x + xOffset;
		long center_y = center.y + yOffset;
		LPoint centerOffset = LPoint_Set(center_x, center_y);
		return LCircle_New(Cell_Now, outputLayer, centerOffset, r);
	}

	LObject CopyPolygon(LLayer outputLayer, LObject originObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LVertex vertex = LObject_GetVertexList(originObject);
		long cnt = LVertex_GetCount(originObject);
		LPoint *points;
		points = (LPoint *)malloc((cnt) * sizeof(LPoint));
		int j = 0;
		while (vertex != NULL)
		{
			LPoint point = LVertex_GetPoint(vertex);
			long point_x = point.x + xOffset;
			long point_y = point.y + yOffset;
			points[j] = LPoint_Set(point_x, point_y);
			j++;
			vertex = LVertex_GetNext(vertex);
		}
		return LPolygon_New(Cell_Now, outputLayer, points, cnt);
	}

	LObject CopyTorus(LLayer outputLayer, LObject originObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LTorusParams tParams;
		LStatus lStatus = LTorus_GetParams(originObject, &tParams);
		if (lStatus == 0)
		{
			/* Define parameters for a torus */
			LTorusParams _tParams;
			long center_x = tParams.ptCenter.x + xOffset;
			long center_y = tParams.ptCenter.y + yOffset;
			_tParams.ptCenter = LPoint_Set(center_x, center_y);
			_tParams.nInnerRadius = tParams.nInnerRadius;
			_tParams.nOuterRadius = tParams.nOuterRadius;
			_tParams.dStartAngle = tParams.dStartAngle;
			_tParams.dStopAngle = tParams.dStopAngle;
			return LTorus_CreateNew(Cell_Now, outputLayer, &_tParams);
		}
		return NULL;
	}

	LObject CopyPie(LLayer outputLayer, LObject originObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LPieParams pParams;
		LStatus lStatus = LPie_GetParams(originObject, &pParams);
		if (lStatus == 0)
		{
			LPieParams _pParams;
			long center_x = pParams.ptCenter.x + xOffset;
			long center_y = pParams.ptCenter.y + yOffset;
			_pParams.ptCenter = LPoint_Set(center_x, center_y);
			_pParams.nRadius = pParams.nRadius;
			_pParams.dStartAngle = pParams.dStartAngle;
			_pParams.dStopAngle = pParams.dStopAngle;
			return LPie_CreateNew(Cell_Now, outputLayer, &_pParams);
		}
		return NULL;
	}

	LObject CopyObject(LLayer outputLayer, LObject selectedObject, long xOffset, long yOffset)
	{

		LShapeType selectedShapeType = LObject_GetShape(selectedObject);

		switch (selectedShapeType)
		{
		case 0: // LBox
		{
			return CopyRectangle(outputLayer, selectedObject, xOffset, yOffset);
		}
		case 1: // LCircle
		{
			return CopyCircle(outputLayer, selectedObject, xOffset, yOffset);
		}
		case 3: // LPolygon
		{
			return CopyPolygon(outputLayer, selectedObject, xOffset, yOffset);
		}
		case 4: // LTorus
		{
			return CopyTorus(outputLayer, selectedObject, xOffset, yOffset);
		}
		case 5: // LPie
		{
			return CopyPie(outputLayer, selectedObject, xOffset, yOffset);
		}
		default:
			return NULL;
		}
	}

	void AccumulateObjectBounds(LObject selectedObject, long *box)
	{
		LShapeType selectedShapeType = LObject_GetShape(selectedObject);
		// Function for selectedObject exmple get the left xcoord
		switch (selectedShapeType)
		{
		case 0: // LBox
		{
			// get rect xmin
			LRect rect = LBox_GetRect(selectedObject);
			box[0] = rect.x0;
			box[1] = rect.y0;
			box[2] = rect.x1;
			box[3] = rect.y1;
			break;
		}
		case 1: // LCircle
		{
			LPoint center = LCircle_GetCenter(selectedObject);
			LCoord r = LCircle_GetRadius(selectedObject);
			box[0] = center.x - r;
			box[1] = center.y - r;
			box[2] = center.x + r;
			box[3] = center.y + r;
			break;
		}
		case 3: // LPolygon
		{
			LVertex vertex = LObject_GetVertexList(selectedObject);
			while (vertex != NULL)
			{
				LPoint point = LVertex_GetPoint(vertex);
				if (point.x < box[0])
					box[0] = point.x;
				if (point.y < box[1])
					box[1] = point.y;
				if (point.x > box[2])
					box[2] = point.x;
				if (point.y > box[3])
					box[3] = point.y;
				vertex = LVertex_GetNext(vertex);
			}
			break;
		}
		case 4: // LTorus
		{
			LTorusParams pParams;
			if (LTorus_GetParams(selectedObject, &pParams) == LStatusOK)
			{
				box[0] = pParams.ptCenter.x - pParams.nOuterRadius;
				box[1] = pParams.ptCenter.y - pParams.nOuterRadius;
				box[2] = pParams.ptCenter.x + pParams.nOuterRadius;
				box[3] = pParams.ptCenter.y + pParams.nOuterRadius;
			}
			break;
		}
		case 5: // LPie
		{
			LPieParams pParams;
			if (LPie_GetParams(selectedObject, &pParams) == LStatusOK)
			{
				box[0] = pParams.ptCenter.x - pParams.nRadius;
				box[1] = pParams.ptCenter.y - pParams.nRadius;
				box[2] = pParams.ptCenter.x + pParams.nRadius;
				box[3] = pParams.ptCenter.y + pParams.nRadius;
			}
			break;
		}
		default:
			break;
		}
		//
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

	LPoint RotatePoint(LPoint p1, LPoint p2, double rad)
	{
		double relX = p1.x - p2.x;
		double relY = p1.y - p2.y;

		long x = relX * cos(rad) - relY * sin(rad) + p2.x;
		long y = relX * sin(rad) + relY * cos(rad) + p2.y;
		return LPoint_Set(x, y);
	}

	LPoint ReflectPointAcrossLine(LPoint p, LPoint linePoint, double rad)
	{
		// Calculate the tangent value of the line's angle
		double slopeTan = tan(rad);
		// Handle the case when tan(pi/2) is encountered
		if (fabs(rad - M_PI / 2) < 1e-6)
		{
			LPoint mirrorPoint;
			mirrorPoint.x = 2 * linePoint.x - p.x;
			mirrorPoint.y = p.y;
			return mirrorPoint;
		}

		// Calculate the constant term 'c' in the equation y = mx + c
		double c = linePoint.y - slopeTan * linePoint.x;

		// Calculate the perpendicular distance from the point to the line
		double distance = fabs(slopeTan * p.x - p.y + c) / sqrt(1 + slopeTan * slopeTan);

		double A = slopeTan;
		double B = -1;
		double C = c;
		// Calculate the mirror coordinates of the point with respect to the line

		long mirrorx = 2 * (linePoint.y - c + slopeTan * p.x + slopeTan * slopeTan * p.y) / (1 + slopeTan * slopeTan);
		long mirrory = 2 * (slopeTan * linePoint.x - slopeTan * p.x + p.y + c) / (1 + slopeTan * slopeTan) - p.y;

		mirrorx = -1 * (2 * A * B * p.y + (A * A - B * B) * p.x + 2 * A * C) / (B * B + A * A);
		mirrory = -1 * (2 * A * B * p.x - (A * A - B * B) * p.y + 2 * B * C) / (B * B + A * A);
		return LPoint_Set(mirrorx, mirrory);
	}

	static void RadialCopies(int absolute)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;
		LDialogItem params[] = {{"Distance (um)", "0"}, {"Center X (um)", "0"}, {"Center Y (um)", "0"}};
		if (!LDialog_MultiLineInputBox(absolute ? "Copy to radius" : "Copy by signed radial offset", params, 3))
			return;
		double unit = LFile_IntUtoMicrons(LCell_GetFile(cell), 1);
		double distance = atof(params[0].value)/unit;
		double cx = atof(params[1].value)/unit, cy = atof(params[2].value)/unit;
		if (!isfinite(distance) || !isfinite(cx) || !isfinite(cy) || (absolute && distance < 0) ||
		    fabs(distance) > WORLD_MAX || fabs(cx) > WORLD_MAX || fabs(cy) > WORLD_MAX)
		{
			LDialog_AlertBox("Invalid distance or center.");
			return;
		}
		int skipped = 0;
		LSelection item = LSelection_GetList();
		while (item)
		{
			LObject obj = LSelection_GetObject(item);
			item = LSelection_GetNext(item);
			if (!obj)
				continue;
			LInstance inst = LObject_GetShape(obj) == LObjInstance ? LObject_GetInstance(obj) : NULL;
			if (!inst && (LObject_GetShape(obj) > LPie || LObject_GetShape(obj) == LWire))
			{
				skipped++;
				continue;
			}
			LRect bounds = inst ? LInstance_GetMbb(inst) : LObject_GetMbb(obj);
			double x = (bounds.x0 + bounds.x1)/2.0 - cx, y = (bounds.y0 + bounds.y1)/2.0 - cy;
			double length = hypot(x,y), amount = absolute ? distance-length : distance;
			/* Match the original +X convention at the reference point. */
			double dx = length ? x*amount/length : amount;
			double dy = length ? y*amount/length : 0;
			if (bounds.x0+dx < -WORLD_MAX || bounds.x1+dx > WORLD_MAX ||
			    bounds.y0+dy < -WORLD_MAX || bounds.y1+dy > WORLD_MAX)
			{
				skipped++;
				continue;
			}
			if (inst)
				skipped += !CopyPlacedInstance(cell, inst, dx, dy, 0, 0);
			else
			{
				LLayer layer = ResolveObjectOutputLayer(cell, &output, obj);
				if (layer && !CopyObject(layer, obj, (long)round(dx), (long)round(dy)))
					skipped++;
			}
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (skipped)
			LDialog_AlertBox("Some items were unsupported, locked or out of range.");
	}

	void CopySelectionByRadialOffset(void) { RadialCopies(0); }
	void CopySelectionToRadius(void) { RadialCopies(1); }

	DEFINE_UNDOABLE_MACRO(UndoableCreateRingArrayBySpacing, CreateRingArrayBySpacing, "Ring Array by Spacing")
	DEFINE_UNDOABLE_MACRO(UndoableCreateRingArrayByAngle, CreateRingArrayByAngle, "Ring Array by Angle")
	DEFINE_UNDOABLE_MACRO(UndoableCreateLinearArrayByOffset, CreateLinearArrayByOffset, "Linear Array by Offset")
	DEFINE_UNDOABLE_MACRO(UndoableCreateLinearArrayByEdgeSpacing, CreateLinearArrayByEdgeSpacing, "Linear Array by Edge Spacing")
	DEFINE_UNDOABLE_MACRO(UndoableFillShapeWithHexagonalArray, FillShapeWithHexagonalArray, "Hexagonal Fill Array")
	DEFINE_UNDOABLE_MACRO(UndoableFillShapeWithConcentricRings, FillShapeWithConcentricRings, "Concentric Fill Array")
	DEFINE_UNDOABLE_MACRO(UndoableRotateSelectionAboutPoint, RotateSelectionAboutPoint, "Rotate Selection")
	DEFINE_UNDOABLE_MACRO(UndoableMirrorSelectionAcrossLine, MirrorSelectionAcrossLine, "Mirror Selection")
	DEFINE_UNDOABLE_MACRO(UndoableCopySelectionByRadialOffset, CopySelectionByRadialOffset, "Copy by Radial Offset")
	DEFINE_UNDOABLE_MACRO(UndoableCopySelectionToRadius, CopySelectionToRadius, "Copy to Radius")

    void ArrayMenu(void)
    {
        const char *choices[] = {"Ring by edge spacing", "Ring by angle", "Linear by pitch", "Linear by edge spacing", "Hexagonal fill", "Concentric fill"};
        switch (LDialog_PickList("Array", choices, 6, 0))
        {
        case 0: UndoableCreateRingArrayBySpacing(); break;
        case 1: UndoableCreateRingArrayByAngle(); break;
        case 2: UndoableCreateLinearArrayByOffset(); break;
        case 3: UndoableCreateLinearArrayByEdgeSpacing(); break;
        case 4: UndoableFillShapeWithHexagonalArray(); break;
        case 5: UndoableFillShapeWithConcentricRings(); break;
        }
    }

    void TransformMenu(void)
    {
        const char *choices[] = {"Rotate", "Mirror", "Radial offset", "Place at radius"};
        switch (LDialog_PickList("Transform copies", choices, 4, 0))
        {
        case 0: UndoableRotateSelectionAboutPoint(); break;
        case 1: UndoableMirrorSelectionAcrossLine(); break;
        case 2: UndoableCopySelectionByRadialOffset(); break;
        case 3: UndoableCopySelectionToRadius(); break;
        }
    }

    void RegisterArrayMacros(void)
    {
#if LEDIT_LEGACY_MENU
        LMacro_Register("ArrayByRingSetDistance_func", "UndoableCreateRingArrayBySpacing");
        LMacro_Register("ArrayByRingSetRad_func", "UndoableCreateRingArrayByAngle");
        LMacro_Register("ArrayByOffsetOneDimension_func", "UndoableCreateLinearArrayByOffset");
        LMacro_Register("ArrayByEdgeDistanceOneDimension_func", "UndoableCreateLinearArrayByEdgeSpacing");
        LMacro_Register("ArrayInObjectByDistanceHexagon_func", "UndoableFillShapeWithHexagonalArray");
        LMacro_Register("ArrayInObjectByRing_func", "UndoableFillShapeWithConcentricRings");
        LMacro_Register("RotateObjectsByPoint_func", "UndoableRotateSelectionAboutPoint");
        LMacro_Register("MirrorObjectsByPointAndRad_func", "UndoableMirrorSelectionAcrossLine");
        LMacro_Register("Diffusion_Selected_Object_ByOffset_func", "UndoableCopySelectionByRadialOffset");
        LMacro_Register("Diffusion_Selected_Object_ByRadius_func", "UndoableCopySelectionToRadius");
#else
        LMacro_Register("Create_Array_func", "ArrayMenu");
        LMacro_Register("Transform_Selection_func", "TransformMenu");
#endif
    }
} /* End of ArrayMacros. */

RegisterArrayMacros();
