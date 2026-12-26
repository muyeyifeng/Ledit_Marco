/*
 * Unified Tanner L-Edit UPI Macro Suite.
 * Combines alignment, arrays, geometric transforms, regular shapes, shape
 * centers, shape conversions, corner rounding, contours, inspection, and undo.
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
module LeditMacros
{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include "ldata.h" /* Main UPI header. */
#include "Ledit_MacroUndo.h"
#include "Ledit_OutputLayer.h"
#include "Ledit_Outline.h"
#include "Ledit_FillBoundary.h"
#include "Ledit_PolygonCircleRoute.h"
#include "Ledit_Inspection.h"
#include "Ledit_CellTools.h"
#include "Ledit_BatchCellBias.h"
#include "Ledit_ClearProperties.h"
#include "Ledit_Scale.h"
#include "Ledit_CircleFit.h"
#include "Ledit_Fillet.h"
#include "Ledit_PolygonExport.h"
#include "Ledit_ArbitraryCircleContour.h"

	/* ======================================================================
	 * Shared geometry, selection, and math utilities
	 * ====================================================================== */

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

	double DistanceBetweenPoints(LPoint p1, LPoint p2)
	{
		return hypot((double)p1.x - (double)p2.x, (double)p1.y - (double)p2.y);
	}

	double DistanceSquaredBetweenPoints(LPoint p1, LPoint p2)
	{
		double dx = (double)p1.x - (double)p2.x;
		double dy = (double)p1.y - (double)p2.y;
		return dx * dx + dy * dy;
	}

	double CalculatePolarAngle(LPoint p1, LPoint p2)
	{
		double angle = atan2((double)p2.y - (double)p1.y, (double)p2.x - (double)p1.x);
		if (angle < 0)
			angle += 2 * M_PI;
		return angle;
	}

	static void ExpandBoundsRect(LRect *bounds, long x0, long y0, long x1, long y1)
	{
		long minX = x0 < x1 ? x0 : x1;
		long maxX = x0 < x1 ? x1 : x0;
		long minY = y0 < y1 ? y0 : y1;
		long maxY = y0 < y1 ? y1 : y0;
		if (minX < bounds->x0) bounds->x0 = minX;
		if (maxX > bounds->x1) bounds->x1 = maxX;
		if (minY < bounds->y0) bounds->y0 = minY;
		if (maxY > bounds->y1) bounds->y1 = maxY;
	}

	static void AccumulateObjectBoundsRect(LObject selectedObject, LRect *bounds)
	{
		LShapeType selectedShapeType = LObject_GetShape(selectedObject);
		if (selectedShapeType == LObjInstance)
		{
			LInstance inst = LObject_GetInstance(selectedObject);
			if (!inst)
				return;
			LRect r = LInstance_GetMbb(inst);
			ExpandBoundsRect(bounds, r.x0, r.y0, r.x1, r.y1);
			return;
		}
		switch (selectedShapeType)
		{
		case LBox:
		{
			LRect rect = LBox_GetRect(selectedObject);
			ExpandBoundsRect(bounds, rect.x0, rect.y0, rect.x1, rect.y1);
			break;
		}
		case LCircle:
		{
			LPoint center = LCircle_GetCenter(selectedObject);
			LCoord r = LCircle_GetRadius(selectedObject);
			ExpandBoundsRect(bounds, center.x - r, center.y - r, center.x + r, center.y + r);
			break;
		}
		case LWire:
		case LPolygon:
		{
			LVertex vertex = LObject_GetVertexList(selectedObject);
			while (vertex != NULL)
			{
				LPoint point = LVertex_GetPoint(vertex);
				ExpandBoundsRect(bounds, point.x, point.y, point.x, point.y);
				vertex = LVertex_GetNext(vertex);
			}
			break;
		}
		case LTorus:
		{
			LTorusParams pParams;
			if (LTorus_GetParams(selectedObject, &pParams) == LStatusOK)
				ExpandBoundsRect(bounds,
				                 pParams.ptCenter.x - pParams.nOuterRadius,
				                 pParams.ptCenter.y - pParams.nOuterRadius,
				                 pParams.ptCenter.x + pParams.nOuterRadius,
				                 pParams.ptCenter.y + pParams.nOuterRadius);
			break;
		}
		case LPie:
		{
			LPieParams pParams;
			if (LPie_GetParams(selectedObject, &pParams) == LStatusOK)
				ExpandBoundsRect(bounds,
				                 pParams.ptCenter.x - pParams.nRadius,
				                 pParams.ptCenter.y - pParams.nRadius,
				                 pParams.ptCenter.x + pParams.nRadius,
				                 pParams.ptCenter.y + pParams.nRadius);
			break;
		}
		default:
			break;
		}
	}

	/* Keep the layout's vertex order, including concave edges. Translate
	   before taking cross products to avoid cancellation far from zero. */
	int ShapeMoments(const DPoint *points, int count, DPoint *center, double *area)
	{
		if (count < 3) return 0;
		double sum = 0, x = 0, y = 0;
		int i;
		for (i = 1; i < count - 1; i++)
		{
			DPoint a = OutlineSubtract(points[i], points[0]);
			DPoint b = OutlineSubtract(points[i + 1], points[0]);
			double cross = OutlineCross(a, b);
			sum += cross;
			x += (a.x + b.x) * cross;
			y += (a.y + b.y) * cross;
		}
		if (!isfinite(sum) || fabs(sum) < 1e-9) return 0;
		*center = OutlinePoint(points[0].x + x / (3 * sum), points[0].y + y / (3 * sum));
		*area = fabs(sum) / 2;
		return fabs(center->x) <= WORLD_MAX && fabs(center->y) <= WORLD_MAX;
	}

	void AddAreaCenter(DPoint *group, double *total, DPoint center, double area)
	{
		*total += area;
		group->x += (center.x - group->x) * (area / (*total));
		group->y += (center.y - group->y) * (area / (*total));
	}

	int ReadShapeCenter(LObject object, DPoint *center, double *area)
	{
		if (!object) return 0;
		LShapeType shape = LObject_GetShape(object);
		if (shape == LCircle)
		{
			LPoint p = LCircle_GetCenter(object);
			double r = LCircle_GetRadius(object);
			*center = OutlinePoint(p.x, p.y);
			*area = M_PI * r * r;
			return r > 0;
		}
		if (shape != LPolygon && shape != LBox) return 0;
		LayoutOutline outline = {0};
		int ok = ReadLayoutOutline(object, &outline, 0, 0.1, 0);
		CloseLayoutOutline(&outline);
		ok = ok && ShapeMoments(outline.points, outline.count, center, area);
		FreeLayoutOutline(&outline);
		return ok;
	}

	/* ======================================================================
	 * 1. Alignment macros
	 * ====================================================================== */

	/* Translate coordinates in place using the setter for each supported UPI shape. */
	static void TranslateObject(LObject selectedObject, long xOffset, long yOffset)
	{
		LCell Cell_Now = LCell_GetVisible();
		LShapeType selectedShapeType = LObject_GetShape(selectedObject);
		if (selectedShapeType == LObjInstance)
		{
			if ((xOffset || yOffset) && !MoveTrackedInstance(Cell_Now, LObject_GetInstance(selectedObject), xOffset, yOffset) && activeMacroUndo)
				activeMacroUndo->skipped++;
			return;
		}
		if (selectedShapeType < LBox || selectedShapeType > LPie ||
		    (xOffset == 0 && yOffset == 0) || !RecordMacroObjectEdit(Cell_Now, selectedObject))
			return;

		switch (selectedShapeType)
		{
		case LBox:
		{
			LRect rect = LBox_GetRect(selectedObject);
			rect.x0 += xOffset;
			rect.y0 += yOffset;
			rect.x1 += xOffset;
			rect.y1 += yOffset;
			LBox_Set(Cell_Now, selectedObject, rect);
			break;
		}
		case LCircle:
		{
			LPoint center = LCircle_GetCenter(selectedObject);
			LCoord r = LCircle_GetRadius(selectedObject);
			center.x += xOffset;
			center.y += yOffset;
			LCircle_Set(Cell_Now, selectedObject, center, r);
			break;
		}
		case LWire:
		case LPolygon:
		{
			if (selectedShapeType == LPolygon && LPolygon_HasCurve(selectedObject))
			{
				LMagnification mag = {1, 1};
				LObject_Transform_Ex99(selectedObject, LTransform_Set_Ex99(xOffset, yOffset, LRotate0, mag));
				break;
			}
			LVertex vertex = LObject_GetVertexList(selectedObject);
			while (vertex != NULL)
			{
				LPoint point = LVertex_GetPoint(vertex);
				point.x += xOffset;
				point.y += yOffset;
				LVertex_SetPoint(vertex, point);
				vertex = LVertex_GetNext(vertex);
			}
			break;
		}
		case LTorus:
		{
			LTorusParams pParams;
			if (LTorus_GetParams(selectedObject, &pParams) == LStatusOK)
			{
				pParams.ptCenter.x += xOffset;
				pParams.ptCenter.y += yOffset;
				LTorus_SetParams(Cell_Now, selectedObject, &pParams);
			}
			break;
		}
		case LPie:
		{
			LPieParams pParams;
			if (LPie_GetParams(selectedObject, &pParams) == LStatusOK)
			{
				pParams.ptCenter.x += xOffset;
				pParams.ptCenter.y += yOffset;
				LPie_SetParams(Cell_Now, selectedObject, &pParams);
			}
			break;
		}
		default:
			break;
		}
	}

	static void AlignSelectionByMode(int mode)
	{
		LRect target = {WORLD_MAX, WORLD_MAX, -WORLD_MAX, -WORLD_MAX};
		LSelection selection;
		for (selection = LSelection_GetList(); selection != NULL; selection = LSelection_GetNext(selection))
			AccumulateObjectBoundsRect(LSelection_GetObject(selection), &target);
		if (target.x0 > target.x1 || target.y0 > target.y1)
			return;

		long xCenterTarget = (target.x0 + target.x1) / 2;
		long yCenterTarget = (target.y0 + target.y1) / 2;
		for (selection = LSelection_GetList(); selection != NULL; selection = LSelection_GetNext(selection))
		{
			LObject obj = LSelection_GetObject(selection);
			LRect bounds = {WORLD_MAX, WORLD_MAX, -WORLD_MAX, -WORLD_MAX};
			AccumulateObjectBoundsRect(obj, &bounds);
			if (bounds.x0 > bounds.x1 || bounds.y0 > bounds.y1)
				continue;
			long dx = 0, dy = 0;
			switch (mode)
			{
			case 0: dx = target.x0 - bounds.x0; break;
			case 1: dx = target.x1 - bounds.x1; break;
			case 2: dy = target.y0 - bounds.y0; break;
			case 3: dy = target.y1 - bounds.y1; break;
			case 4:
				dx = xCenterTarget - (bounds.x0 + bounds.x1) / 2;
				dy = yCenterTarget - (bounds.y0 + bounds.y1) / 2;
				break;
			}
			TranslateObject(obj, dx, dy);
		}
		LDisplay_Refresh();
	}

	void AlignSelection(void)
	{
		const char *modes[] = {"Left edges", "Right edges", "Bottom edges", "Top edges", "Centers"};
		int mode = LDialog_PickList("Align selection", modes, 5, 0);
		if (mode >= 0 && mode < 5)
			AlignSelectionByMode(mode);
	}

	/* ======================================================================
	 * 2. Array, rotation, mirror, and radial copy macros
	 * ====================================================================== */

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
			double a = mode == 2 ? 2 * angle : angle;
			double u = t.translation.x - dx, v = t.translation.y - dy;
			if (mode == 2)
				v = -v;
			x = dx + u * cos(a) - v * sin(a);
			y = dy + u * sin(a) + v * cos(a);
			double degrees = fabs(t.orientation);
			int reflected = t.orientation < 0;
			if (mode == 2)
			{
				degrees = -degrees;
				reflected = !reflected;
			}
			degrees = fmod(degrees + a * 180 / M_PI, 360);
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

	/* Unified 2D rigid point transforms:
	   mode 0 = translate by (ref.x, ref.y)
	   mode 1 = rotate about ref by rad (precomputed cosA, sinA)
	   mode 2 = reflect across line through ref at angle rad (cos2A, sin2A) */
	typedef struct
	{
		int mode;
		LPoint ref;
		double cosA, sinA;
		double deg;
	} RigidTransform2D;

	static RigidTransform2D MakeRigidTransform(int mode, LPoint ref, double rad)
	{
		RigidTransform2D t;
		t.mode = mode;
		t.ref = ref;
		t.deg = rad * 180.0 / M_PI;
		if (mode == 1)
		{
			t.cosA = cos(rad);
			t.sinA = sin(rad);
		}
		else if (mode == 2)
		{
			t.cosA = cos(2 * rad);
			t.sinA = sin(2 * rad);
		}
		else
		{
			t.cosA = 1.0;
			t.sinA = 0.0;
		}
		return t;
	}

	static LPoint ApplyRigidTransform(LPoint p, const RigidTransform2D *t)
	{
		if (t->mode == 0)
			return LPoint_Set(p.x + t->ref.x, p.y + t->ref.y);
		double dx = (double)p.x - (double)t->ref.x;
		double dy = (double)p.y - (double)t->ref.y;
		if (t->mode == 1)
			return LPoint_Set((long)round(dx * t->cosA - dy * t->sinA + t->ref.x),
			                  (long)round(dx * t->sinA + dy * t->cosA + t->ref.y));
		/* Reflection across line through ref at angle rad:
		   (dx', dy') = (dx*cos(2a) + dy*sin(2a), dx*sin(2a) - dy*cos(2a)). */
		return LPoint_Set((long)round(dx * t->cosA + dy * t->sinA + t->ref.x),
		                  (long)round(dx * t->sinA - dy * t->cosA + t->ref.y));
	}

	static void TransformArcAngles(double startAngle, double stopAngle,
	                               const RigidTransform2D *t,
	                               double *outStart, double *outStop)
	{
		if (t->mode == 0)
		{
			*outStart = startAngle;
			*outStop = stopAngle;
		}
		else if (t->mode == 1)
		{
			*outStart = startAngle + t->deg;
			*outStop = stopAngle + t->deg;
		}
		else
		{
			double span = stopAngle - startAngle;
			if (span < 0) span += 360.0;
			double s = startAngle > 180.0 ? startAngle - 360.0 : startAngle;
			*outStart = 2 * t->deg - s - span;
			*outStop = 2 * t->deg - s;
		}
	}

	static LObject TransformShapeObject(LCell cell, LLayer outputLayer, LObject obj,
	                                    const RigidTransform2D *t)
	{
		LShapeType shape = LObject_GetShape(obj);
		switch (shape)
		{
		case LBox:
		{
			LRect rect = LBox_GetRect(obj);
			if (t->mode == 0)
				return LBox_New(cell, outputLayer,
				                rect.x0 + t->ref.x, rect.y0 + t->ref.y,
				                rect.x1 + t->ref.x, rect.y1 + t->ref.y);
			LPoint points[4];
			points[0] = ApplyRigidTransform(LPoint_Set(rect.x0, rect.y0), t);
			points[1] = ApplyRigidTransform(LPoint_Set(rect.x0, rect.y1), t);
			points[2] = ApplyRigidTransform(LPoint_Set(rect.x1, rect.y1), t);
			points[3] = ApplyRigidTransform(LPoint_Set(rect.x1, rect.y0), t);
			return LPolygon_New(cell, outputLayer, points, 4);
		}
		case LCircle:
		{
			LPoint center = ApplyRigidTransform(LCircle_GetCenter(obj), t);
			return LCircle_New(cell, outputLayer, center, LCircle_GetRadius(obj));
		}
		case LPolygon:
		{
			long cnt = LVertex_GetCount(obj);
			if (cnt <= 0)
				return NULL;
			LPoint *points = (LPoint *)malloc((size_t)cnt * sizeof(LPoint));
			if (!points)
				return NULL;
			LVertex vertex = LObject_GetVertexList(obj);
			long j = 0;
			while (vertex != NULL && j < cnt)
			{
				points[j++] = ApplyRigidTransform(LVertex_GetPoint(vertex), t);
				vertex = LVertex_GetNext(vertex);
			}
			LObject created = LPolygon_New(cell, outputLayer, points, j);
			free(points);
			return created;
		}
		case LTorus:
		{
			LTorusParams src;
			if (LTorus_GetParams(obj, &src) != LStatusOK)
				return NULL;
			LTorusParams dst = src;
			dst.ptCenter = ApplyRigidTransform(src.ptCenter, t);
			TransformArcAngles(src.dStartAngle, src.dStopAngle, t, &dst.dStartAngle, &dst.dStopAngle);
			return LTorus_CreateNew(cell, outputLayer, &dst);
		}
		case LPie:
		{
			LPieParams src;
			if (LPie_GetParams(obj, &src) != LStatusOK)
				return NULL;
			LPieParams dst = src;
			dst.ptCenter = ApplyRigidTransform(src.ptCenter, t);
			TransformArcAngles(src.dStartAngle, src.dStopAngle, t, &dst.dStartAngle, &dst.dStopAngle);
			return LPie_CreateNew(cell, outputLayer, &dst);
		}
		default:
			return NULL;
		}
	}

	static LObject CopyObject(LLayer outputLayer, LObject selectedObject, long xOffset, long yOffset)
	{
		RigidTransform2D t = MakeRigidTransform(0, LPoint_Set(xOffset, yOffset), 0.0);
		return TransformShapeObject(LCell_GetVisible(), outputLayer, selectedObject, &t);
	}

	static void TransformSelectionRigid(int mode)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem mirrorFields[4] = {{"Mirror Center X Coordinate (um)", "0"},
		                               {"Mirror Center Y Coordinate (um)", "0"},
		                               {"Mirror Degree (0-180)", "0"},
		                               {"Keep Original Objects (1 = yes, 0 = no)", "1"}};
		LDialogItem rotateFields[4] = {{"Rotate Center X Coordinate (um)", "0"},
		                               {"Rotate Center Y Coordinate (um)", "0"},
		                               {"Rotate degree (0-360)", "0"},
		                               {"Keep Original Objects (1 = yes, 0 = no)", "1"}};
		LDialogItem *fields = mode == 2 ? mirrorFields : rotateFields;
		const char *title = mode == 2 ? "Mirror Objects By Point And Rad" : "Rotate Objects By Point";
		if (!LDialog_MultiLineInputBox(title, fields, 4))
			return;

		LFile file = LCell_GetFile(cell);
		long xcoord = LFile_MicronsToIntU(file, atof(fields[0].value));
		long ycoord = LFile_MicronsToIntU(file, atof(fields[1].value));
		double rad = atof(fields[2].value) * M_PI / 180.0;
		RigidTransform2D xform = MakeRigidTransform(mode, LPoint_Set(xcoord, ycoord), rad);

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
				if (!CopyPlacedInstance(cell, LObject_GetInstance(selectedObject), xcoord, ycoord, rad, mode))
					failedInstances++;
				continue;
			}
			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, selectedObject);
			if (outputLayer == NULL)
				continue;
			TransformShapeObject(cell, outputLayer, selectedObject, &xform);
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (failedInstances)
			LDialog_AlertBox("Some instances were locked, unsupported or could not be copied.");
	}

	void MirrorSelectionAcrossLine(void) { TransformSelectionRigid(2); }
	void RotateSelectionAboutPoint(void) { TransformSelectionRigid(1); }

	/* Use the selected circle center as the origin of the polar array. */
	static int ReadSingleCircleSelection(LCell cell, OutputLayerChoice *output,
	                                     LObject *circleOut, LLayer *layerOut)
	{
		if (!ChooseOutputLayer(cell, 1, output))
			return 0;
		LSelection selection = LSelection_GetList();
		if (CountSelectedObjects(selection) != 1)
		{
			LDialog_AlertBox("Just Support 1 Object");
			return 0;
		}
		LObject object1 = LSelection_GetObject(selection);
		if (LObject_GetShape(object1) != LCircle)
		{
			LDialog_AlertBox("Just Support Circle Object Array");
			return 0;
		}
		LLayer outputLayer = ResolveObjectOutputLayer(cell, output, object1);
		if (outputLayer == NULL)
		{
			ReportSkippedOutputLayers(output);
			return 0;
		}
		*circleOut = object1;
		*layerOut = outputLayer;
		return 1;
	}

	void CreateRingArrayByAngle(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		LObject object1;
		LLayer outputLayer;
		if (!ReadSingleCircleSelection(cell, &output, &object1, &outputLayer))
			return;

		LDialogItem Dialog_Items[3] = {{"Array Degree Offset (0-360)", "0"},
		                               {"Array Start Dimension deg (0-360)", "0"},
		                               {"Ring Radius(um)", "1"}};
		if (!LDialog_MultiLineInputBox("Array By Ring Set Rad", Dialog_Items, 3))
			return;

		LFile file = LCell_GetFile(cell);
		double degOffset = atof(Dialog_Items[0].value);
		double rad = atof(Dialog_Items[1].value) * M_PI / 180.0;
		long radius = LFile_MicronsToIntU(file, atof(Dialog_Items[2].value));
		double rad_offset = degOffset * M_PI / 180.0;
		if (!(rad_offset > 0) || radius <= 0)
			return;

		int maxCircle = (int)ceil(2 * M_PI / rad_offset);
		int j;
		for (j = 0; j < maxCircle; j++)
		{
			double theta = rad + rad_offset * j;
			CopyObject(outputLayer, object1, (long)round(radius * cos(theta)), (long)round(radius * sin(theta)));
		}
		LDisplay_Refresh();
	}

	void CreateRingArrayBySpacing(void)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		LObject object1;
		LLayer outputLayer;
		if (!ReadSingleCircleSelection(cell, &output, &object1, &outputLayer))
			return;

		LDialogItem Dialog_Items[4] = {{"Array Edge Distance(um)", "1"},
		                               {"Array Start Dimension deg (0-360)", "0"},
		                               {"Ring Radius(um)", "1"},
		                               {"Adaptive Distance (1 = yes, 0 = no)", "1"}};
		if (!LDialog_MultiLineInputBox("Array By Ring Set Distance", Dialog_Items, 4))
			return;

		LFile file = LCell_GetFile(cell);
		long distance = LFile_MicronsToIntU(file, atof(Dialog_Items[0].value));
		double rad = atof(Dialog_Items[1].value) * M_PI / 180.0;
		long radius = LFile_MicronsToIntU(file, atof(Dialog_Items[2].value));
		int adapDis = atoi(Dialog_Items[3].value);

		LCoord r = LCircle_GetRadius(object1);
		if (2 * r + distance <= 0)
		{
			LDialog_AlertBox("Value of 'distance' error");
			return;
		}
		int maxCircle = (int)(2 * M_PI * (double)radius / (2 * r + distance));
		if (maxCircle <= 0)
			return;
		double rad_offset = 2 * M_PI / maxCircle;
		if (adapDis != 1)
		{
			rad_offset = asin(2 * distance / M_PI);
			maxCircle = (int)ceil(2 * M_PI / rad_offset);
		}
		int j;
		for (j = 0; j < maxCircle; j++)
		{
			double theta = rad + rad_offset * j;
			CopyObject(outputLayer, object1, (long)round(radius * cos(theta)), (long)round(radius * sin(theta)));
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
		double rowPitch = fill->pitch * sqrt(3.0) / 2;
		int64_t first = (int64_t)ceil((box.y0 - fill->seed.y - 0.5) / rowPitch);
		int64_t last = (int64_t)floor((box.y1 - fill->seed.y + 0.5) / rowPitch);
		int64_t row, column;
		for (row = first; row <= last; row++)
		{
			double y = fill->seed.y + row * rowPitch;
			double origin = fill->seed.x + (row % 2 ? fill->pitch / 2 : 0);
			int64_t left = (int64_t)ceil((box.x0 - origin - 0.5) / fill->pitch);
			int64_t right = (int64_t)floor((box.x1 - origin + 0.5) / fill->pitch);
			for (column = left; column <= right; column++)
				if (!PlaceFillCircle(fill, origin + column * fill->pitch, y))
					return 0;
		}
		return 1;
	}

	static int GenerateRingFill(CircleFill *fill, FillBounds box, double angle)
	{
		double x = fill->seed.x, y = fill->seed.y;
		double dx = fmax(fabs(box.x0 - x), fabs(box.x1 - x));
		double dy = fmax(fabs(box.y0 - y), fabs(box.y1 - y));
		double nearX = fmax(0, fmax(box.x0 - x, x - box.x1));
		double nearY = fmax(0, fmax(box.y0 - y, y - box.y1));
		int64_t first = (int64_t)fmax(1, ceil((hypot(nearX, nearY) - 1) / fill->pitch));
		int64_t last = (int64_t)floor((hypot(dx, dy) + 1) / fill->pitch);
		/* When the seed is outside a small distant instance, enumerate only
		   the angular interval subtended by a disk enclosing the mask. */
		double cx = (box.x0 + box.x1) / 2 - x, cy = (box.y0 + box.y1) / 2 - y;
		double reach = hypot(box.x1 - box.x0, box.y1 - box.y0) / 2 + 1;
		double distance = hypot(cx, cy), direction = atan2(cy, cx) - angle;
		int64_t i, j;
		for (i = first; i <= last; i++)
		{
			double radius = i * fill->pitch;
			int64_t count = (int64_t)floor(2 * M_PI * i);
			double increment = 2 * M_PI / count;
			int64_t begin = 0, end = count - 1;
			if (distance > reach)
			{
				double span = asin(reach / distance);
				begin = (int64_t)ceil((direction - span) / increment - 1e-8);
				end = (int64_t)floor((direction + span) / increment + 1e-8);
			}
			for (j = begin; j <= end; j++)
			{
				double theta = angle + ((j % count + count) % count) * increment;
				if (!PlaceFillCircle(fill, x + radius * cos(theta), y + radius * sin(theta)))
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
		if (!LDialog_MultiLineInputBox(rings ? "Concentric fill" : "Hexagonal fill", params, rings ? 2 : 1))
			goto done;
		char *end;
		double gap = strtod(params[0].value, &end);
		if (end == params[0].value || *end || !isfinite(gap) || fabs(gap) > LFile_IntUtoMicrons(file, WORLD_MAX))
		{
			LDialog_AlertBox("Invalid edge spacing.");
			goto done;
		}
		fill.pitch = 2.0 * fill.radius + LFile_MicronsToIntU(file, gap);
		double angle = rings ? strtod(params[1].value, &end) : 0;
		if (fill.pitch <= 0 || !isfinite(angle) || (rings && (end == params[1].value || *end)))
		{
			LDialog_AlertBox("Enter a valid angle and a positive center pitch.");
			goto done;
		}
		FillBounds box = fill.mask.root.bounds;
		box.x0 = fmax(-WORLD_MAX, box.x0);
		box.y0 = fmax(-WORLD_MAX, box.y0);
		box.x1 = fmin(WORLD_MAX, box.x1);
		box.y1 = fmin(WORLD_MAX, box.y1);
		if (box.x0 > box.x1 || box.y0 > box.y1)
		{
			LDialog_AlertBox("Boundary outside the design coordinate range.");
			goto done;
		}
		int ok = rings ? GenerateRingFill(&fill, box, fmod(angle, 360) * M_PI / 180) : GenerateHexFill(&fill, box);
		LDisplay_Refresh();
		if (!ok)
			LDialog_AlertBox("Circle creation stopped. Use Undo_Last_Macro to remove any partial result.");
		else if (!fill.created)
			LDialog_AlertBox("No additional circle centers inside this boundary at the chosen pitch.");
	done:
		ReleaseFillBoundary(&fill.mask);
	}

	void FillShapeWithConcentricRings(void) { FillSelectedBoundary(1); }
	void FillShapeWithHexagonalArray(void) { FillSelectedBoundary(0); }

	/* Convert an edge-to-edge gap to a translation along the requested direction. */
	static int CalculateEdgeSpacingOffset(LObject selectedObject, long distance, double cosA, double sinA, double *offset)
	{
		double diameter = 0;
		switch (LObject_GetShape(selectedObject))
		{
		case LCircle:
			diameter = 2.0 * LCircle_GetRadius(selectedObject);
			break;
		case LTorus:
		{
			LTorusParams tParams;
			if (LTorus_GetParams(selectedObject, &tParams) != LStatusOK)
				return 0;
			diameter = 2.0 * tParams.nOuterRadius;
			break;
		}
		case LPie:
		{
			LPieParams pParams;
			if (LPie_GetParams(selectedObject, &pParams) != LStatusOK)
				return 0;
			diameter = 2.0 * pParams.nRadius;
			break;
		}
		default:
			return 0;
		}
		offset[0] = (diameter + distance) * cosA;
		offset[1] = (diameter + distance) * sinA;
		return 1;
	}

	static void CreateLinearArray(int byEdgeSpacing)
	{
		LCell cell = LCell_GetVisible();
		OutputLayerChoice output;
		if (!ChoosePlacementOutput(cell, &output))
			return;

		LDialogItem Dialog_Items[3] = {{"", "1"},
		                               {"Array Number", "2"},
		                               {"Array Dimension deg (0-360)", "0"}};
		strcpy(Dialog_Items[0].prompt, byEdgeSpacing ? "Array Edge Distance(um)" : "Array Center Distance(um)");
		const char *title = byEdgeSpacing ? "Array By Edge Distance One Dimension" : "Array By Offset One Dimension";
		if (!LDialog_MultiLineInputBox(title, Dialog_Items, 3))
			return;

		long distance = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value));
		int arrayNumber = atoi(Dialog_Items[1].value);
		double deg = atof(Dialog_Items[2].value);

		if (arrayNumber > 1 && isfinite(deg))
		{
			double rad = deg * M_PI / 180.0;
			double cosA = cos(rad), sinA = sin(rad);
			int failures = 0;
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
					double pitch = (double)distance;
					if (byEdgeSpacing)
					{
						LRect box = LInstance_GetMbb(inst);
						pitch += fabs(cosA) * (box.x1 - box.x0) + fabs(sinA) * (box.y1 - box.y0);
					}
					double xOffset = pitch * cosA, yOffset = pitch * sinA;
					int k;
					for (k = 1; k < arrayNumber; k++)
						if (!CopyPlacedInstance(cell, inst, k * xOffset, k * yOffset, 0, 0))
						{
							failures++;
							break;
						}
					continue;
				}
				LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, selectedObject);
				if (outputLayer == NULL)
					continue;
				double offset[2];
				if (byEdgeSpacing)
				{
					if (!CalculateEdgeSpacingOffset(selectedObject, distance, cosA, sinA, offset))
						continue;
				}
				else
				{
					offset[0] = distance * cosA;
					offset[1] = distance * sinA;
				}
				int i;
				for (i = 1; i < arrayNumber; i++)
					CopyObject(outputLayer, selectedObject, (long)round(i * offset[0]), (long)round(i * offset[1]));
			}
			if (failures)
				LDialog_AlertBox("Some instance arrays could not be completed.");
		}

		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
	}

	void CreateLinearArrayByEdgeSpacing(void) { CreateLinearArray(1); }
	void CreateLinearArrayByOffset(void) { CreateLinearArray(0); }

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
		double distance = atof(params[0].value) / unit;
		double cx = atof(params[1].value) / unit, cy = atof(params[2].value) / unit;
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
			double x = (bounds.x0 + bounds.x1) / 2.0 - cx, y = (bounds.y0 + bounds.y1) / 2.0 - cy;
			double length = hypot(x, y), amount = absolute ? distance - length : distance;
			/* Match the original +X convention at the reference point. */
			double dx = length ? x * amount / length : amount;
			double dy = length ? y * amount / length : 0;
			if (bounds.x0 + dx < -WORLD_MAX || bounds.x1 + dx > WORLD_MAX ||
			    bounds.y0 + dy < -WORLD_MAX || bounds.y1 + dy > WORLD_MAX)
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

	/* ======================================================================
	 * 3. Regular shape drawing macros
	 * ====================================================================== */

	/* Sample one vertex per equal angular step around the supplied center. */
	static void CreateRegularPolygon(LCell cell, LLayer outputLayer, LPoint center,
	                                 double radius, int edgeNum, double rad)
	{
		LPoint *points = (LPoint *)malloc((size_t)edgeNum * sizeof(LPoint));
		if (!points)
			return;
		int i;
		double step = 2 * M_PI / edgeNum;
		for (i = 0; i < edgeNum; i++)
		{
			double angle = rad + i * step;
			points[i] = LPoint_Set((long)round(center.x + radius * sin(angle)),
			                       (long)round(center.y + radius * cos(angle)));
		}
		LPolygon_New(cell, outputLayer, points, edgeNum);
		free(points);
	}

	static void DrawRegularPolygonDialog(int bySideLength)
	{
		LCell cell = LCell_GetVisible();
		LLayer outputLayer = PickOutputLayer(cell);
		if (outputLayer == NULL)
			return;

		LDialogItem Dialog_Items[3] = {{"Edge Number (>=3)", "3"},
		                               {"", "1"},
		                               {"Rota Deg (0-360)", "0"}};
		strcpy(Dialog_Items[1].prompt, bySideLength ? "Side length (um)" : "Radius (Outer, um)");
		const char *title = bySideLength ? "Draw regular polygon by side length" : "Draw Polygon By Radius";
		if (!LDialog_MultiLineInputBox(title, Dialog_Items, 3))
			return;

		int edgeNum = atoi(Dialog_Items[0].value);
		long size = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[1].value));
		double rad = atof(Dialog_Items[2].value) * M_PI / 180.0;
		if (edgeNum < 3)
		{
			LDialog_AlertBox("A polygon needs at least three sides.");
			return;
		}
		if (size <= 0)
		{
			LDialog_AlertBox(bySideLength ? "The side length must be positive." : "The circumradius must be positive.");
			return;
		}
		double radius = bySideLength ? (double)size / (2.0 * sin(M_PI / edgeNum)) : (double)size;
		CreateRegularPolygon(cell, outputLayer, LPoint_Set(0, 0), radius, edgeNum, rad);
		LDisplay_Refresh();
	}

	void DrawRegularPolygonBySideLength(void) { DrawRegularPolygonDialog(1); }
	void DrawRegularPolygonByCircumradius(void) { DrawRegularPolygonDialog(0); }

	void DrawEllipsePolygon(void)
	{
		LCell cell = LCell_GetVisible();
		LLayer outputLayer = PickOutputLayer(cell);
		if (outputLayer == NULL)
			return;

		LDialogItem Dialog_Items[4] = {{"Ellipse a (um)", "1"},
		                               {"Ellipse b (um)", "1"},
		                               {"Rota Deg (0-360)", "0"},
		                               {"Polygon number", "100"}};
		if (!LDialog_MultiLineInputBox(" Draw Ellipse", Dialog_Items, 4))
			return;

		LFile file = LCell_GetFile(cell);
		long a = LFile_MicronsToIntU(file, atof(Dialog_Items[0].value));
		long b = LFile_MicronsToIntU(file, atof(Dialog_Items[1].value));
		double rad = atof(Dialog_Items[2].value) * M_PI / 180.0;
		int n = atoi(Dialog_Items[3].value);
		if (a <= 0 || b <= 0 || n < 3)
			return;

		LPoint *points = (LPoint *)malloc((size_t)n * sizeof(LPoint));
		if (!points)
			return;
		double step = 2 * M_PI / n;
		double cosR = cos(rad), sinR = sin(rad);
		int i;
		for (i = 0; i < n; i++)
		{
			double angle = i * step;
			double x = a * cos(angle);
			double y = b * sin(angle);
			points[i] = LPoint_Set((long)round(x * cosR - y * sinR),
			                       (long)round(x * sinR + y * cosR));
		}
		LPolygon_New(cell, outputLayer, points, n);
		free(points);
		LDisplay_Refresh();
	}

	/* ======================================================================
	 * 4. Shape center marker macros
	 * ====================================================================== */

	/* Legacy all-circle mode uses the polygon of centers, not disk areas. */
	DPoint centerPole;

	int CompareCenterAngles(const void *a, const void *b)
	{
		DPoint p = OutlineSubtract(*(const DPoint *)a, centerPole);
		DPoint q = OutlineSubtract(*(const DPoint *)b, centerPole);
		double angle = atan2(p.y, p.x) - atan2(q.y, q.x);
		if (!angle) angle = OutlineDot(p, p) - OutlineDot(q, q);
		return (angle > 0) - (angle < 0);
	}

	DPoint CircleGroupCenter(DPoint *points, int n)
	{
		int i, pole = 0;
		DPoint mean = OutlinePoint(0, 0), center;
		double area;
		for (i = 0; i < n; i++)
		{
			mean.x += points[i].x;
			mean.y += points[i].y;
			if (points[i].y < points[pole].y ||
			    (points[i].y == points[pole].y && points[i].x < points[pole].x))
				pole = i;
		}
		centerPole = points[pole];
		qsort(points, n, sizeof(*points), CompareCenterAngles);
		if (ShapeMoments(points, n, &center, &area))
			return center;
		return OutlinePoint(mean.x / n, mean.y / n);
	}

	void DrawCircleAtSelectionCenter(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection item;
		int n = CountSelectedObjects(LSelection_GetList()), allCircles = 1;
		if (!n)
		{
			LDialog_AlertBox("Select polygons, boxes or circles.");
			return;
		}
		DPoint *points = malloc((size_t)n * sizeof(*points));
		if (!points)
		{
			LDialog_AlertBox("Cannot allocate center coordinates.");
			return;
		}
		DPoint group = OutlinePoint(0, 0);
		double total = 0;
		int i = 0;
		for (item = LSelection_GetList(); item; item = LSelection_GetNext(item))
		{
			LObject object = LSelection_GetObject(item);
			double area;
			if (!ReadShapeCenter(object, &points[i], &area))
			{
				LDialog_AlertBox("Select only readable polygons, boxes or circles with positive area.");
				free(points);
				return;
			}
			if (LObject_GetShape(object) != LCircle)
				allCircles = 0;
			AddAreaCenter(&group, &total, points[i], area);
			i++;
		}
		const char *modes[] = {"Area centroid of selection", "One circle per object", "Center of circle pattern"};
		int mode = n == 1 ? 0 : LDialog_PickList("Circle placement", modes, allCircles ? 3 : 2, allCircles ? 2 : 0);
		if (mode == 2)
			group = CircleGroupCenter(points, n);
		if (mode >= 0 && mode < 3)
		{
			LDialogItem fields[] = {{"Radius (um)", "1"}};
			LCoord radius;
			if (LDialog_MultiLineInputBox("Draw circle at shape center", fields, 1))
			{
				if (!ReadLayoutDistance(LCell_GetFile(cell), fields[0].value, &radius) || radius <= 0)
					LDialog_AlertBox("Enter a positive radius at least one database unit.");
				else
				{
					LLayer layer = PickOutputLayer(cell);
					int count = mode == 1 ? n : 1;
					for (i = 0; layer && i < count; i++)
					{
						DPoint p = mode == 1 ? points[i] : group;
						if (!LCircle_New(cell, layer, LPoint_Set((long)round(p.x), (long)round(p.y)), radius))
						{
							LDialog_AlertBox("Could not create all marker circles.");
							break;
						}
					}
					if (layer)
						LDisplay_Refresh();
				}
			}
		}
		free(points);
	}

	/* ======================================================================
	 * 5. Shape conversion and corner rounding macros
	 * ====================================================================== */

	enum CircleMode { EqualAreaCircle, InscribedCircle, EnclosingCircle };

	/* Measure each source outline once before applying the requested circle-fitting mode. */
	static int MeasureConversionCircle(LCell cell, LLayer layer, LObject object, int mode,
	                                   LayoutCircle *circle, int *approximate)
	{
		LShapeType shape = LObject_GetShape(object);
		if (shape == LCircle)
		{
			LPoint center = LCircle_GetCenter(object);
			circle->center = OutlinePoint(center.x, center.y);
			circle->radius = LCircle_GetRadius(object);
			return circle->radius > 0;
		}

		int curved = shape == LPie || shape == LTorus || shape == LWire ||
		             (shape == LPolygon && LPolygon_HasCurve(object));
		double sagitta = 0.2;
		double margin = curved ? sagitta : 0;
		LayoutOutline outline = {0};
		int readable = ReadShapeOutline(cell, layer, object, &outline, 0, sagitta, 0);
		CloseLayoutOutline(&outline);
		double area = OutlineArea(&outline);
		if (!readable || outline.count < 3 || area <= 0)
		{
			FreeLayoutOutline(&outline);
			return 0;
		}

		if (mode == InscribedCircle)
		{
			*circle = FindInscribedCircle(&outline, margin, approximate);
			circle->radius = floor(circle->radius + 1e-8);
		}
		else if (mode == EnclosingCircle)
		{
			*circle = FindEnclosingCircle(&outline);
			circle->radius = ceil(circle->radius + margin - 1e-8);
		}
		else
		{
			DPoint centroid;
			double polyArea;
			if (!ShapeMoments(outline.points, outline.count, &centroid, &polyArea))
			{
				FreeLayoutOutline(&outline);
				return 0;
			}
			circle->center = OutlinePoint(round(centroid.x), round(centroid.y));
			circle->radius = round(sqrt(area / M_PI));
		}

		FreeLayoutOutline(&outline);
		return circle->radius > 0 && circle->radius <= WORLD_MAX &&
		       fabs(circle->center.x) + circle->radius <= WORLD_MAX &&
		       fabs(circle->center.y) + circle->radius <= WORLD_MAX;
	}

	void ConvertSelectionToCircles(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		if (cell == NULL || selection == NULL)
		{
			LDialog_AlertBox("Select shapes to convert to circles.");
			return;
		}

		const char *modes[] = {"Equal area", "Inscribed circle", "Enclosing circle"};
		int mode = LDialog_PickList("Convert to circle", modes, 3, EqualAreaCircle);
		if (mode < EqualAreaCircle || mode > EnclosingCircle)
			return;
		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;

		int created = 0, skipped = 0, approximate = 0;
		while (selection != NULL)
		{
			LObject object = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (object == NULL)
			{
				skipped++;
				continue;
			}

			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, object);
			if (outputLayer == NULL)
				continue;
			LayoutCircle circle;
			if (MeasureConversionCircle(cell, outputLayer, object, mode, &circle, &approximate) &&
			    LCircle_New(cell, outputLayer, LPoint_Set((LCoord)circle.center.x, (LCoord)circle.center.y),
			                (LCoord)circle.radius) != NULL)
				created++;
			else
				skipped++;
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (skipped || approximate)
			LDialog_AlertBox(LFormat("Created %d circles. Skipped %d unsupported or degenerate shapes.%s",
			                         created, skipped, approximate ? " At least one inscribed circle reached the search limit." : ""));
	}

	/* Keep the old command identifier bound to the current circle conversion dialog. */
	void ConvertSelectionToCirclesLegacy(void)
	{
		ConvertSelectionToCircles();
	}

	/* Use the source radius as the apothem so the resulting polygon circumscribes the circle. */
	void ConvertCirclesToRegularPolygons(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		if (cell == NULL || selection == NULL)
			return;

		LDialogItem input[] = {{"Edge number (>=3)", "3"}, {"Rotation (deg)", "0"}};
		if (!LDialog_MultiLineInputBox("Conversion to polygon", input, 2))
			return;
		char *end;
		long sides = strtol(input[0].value, &end, 10);
		if (*end != '\0' || sides < 3 || sides > INT_MAX / (int)sizeof(LPoint))
		{
			LDialog_AlertBox("Enter an integer edge count of at least 3.");
			return;
		}
		double radians = strtod(input[1].value, &end) * M_PI / 180.0;
		if (*end != '\0' || !isfinite(radians))
		{
			LDialog_AlertBox("Enter a finite rotation angle.");
			return;
		}

		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;
		LPoint *points = malloc((size_t)sides * sizeof(*points));
		if (points == NULL)
		{
			LDialog_AlertBox("Could not allocate the polygon vertices.");
			return;
		}

		double step = 2 * M_PI / sides;
		double invCos = 1.0 / cos(M_PI / sides);
		while (selection != NULL)
		{
			LObject object = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (object == NULL || LObject_GetShape(object) != LCircle)
				continue;
			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, object);
			if (outputLayer == NULL)
				continue;
			LPoint center = LCircle_GetCenter(object);
			double radius = LCircle_GetRadius(object) * invCos;
			int i;
			for (i = 0; i < sides; i++)
			{
				double angle = radians + i * step;
				double x = center.x + radius * sin(angle);
				double y = center.y + radius * cos(angle);
				if (fabs(x) > WORLD_MAX || fabs(y) > WORLD_MAX)
					break;
				points[i] = LPoint_Set((LCoord)round(x), (LCoord)round(y));
			}
			if (i == sides)
				LPolygon_New(cell, outputLayer, points, (int)sides);
		}
		free(points);
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
	}

	/* Build a circumscribed hexagon before tessellating its corner fillets. */
	static int CreateRoundedHexagon(LCell cell, LLayer outputLayer, LPoint center,
	                                double apothem, double radius, double minStep)
	{
		LayoutOutline hexagon = {0}, rounded = {0};
		LayoutFillet corners[6];
		int i, created = 0;
		for (i = 0; i < 6; i++)
		{
			if (!OutlineAppend(&hexagon, OutlineArcPoint(OutlinePoint(center.x, center.y),
			                                             apothem / cos(M_PI / 6), M_PI / 6 + i * M_PI / 3)))
				break;
		}
		int reserveSpan;
		for (reserveSpan = 1; i == 6 && reserveSpan >= 0 && !created; reserveSpan--)
		{
			if (!BuildRoundedOutline(&hexagon, &rounded, corners, radius, minStep + sqrt(2.0), reserveSpan))
				continue;
			CloseLayoutOutline(&rounded);
			if (ValidateRoundedOutline(&rounded, minStep, 0))
			{
				LObject object = WriteRoundedOutline(cell, outputLayer, &rounded);
				if (object != NULL)
				{
					SaveFilletSource(object, &hexagon, &rounded);
					created = 1;
				}
			}
		}

		FreeLayoutOutline(&hexagon);
		FreeLayoutOutline(&rounded);
		return created;
	}

	void ConvertCirclesToRoundedHexagons(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		if (cell == NULL || selection == NULL)
			return;
		LFile file = LCell_GetFile(cell);
		LSelection first = selection;
		while (first != NULL && LObject_GetShape(LSelection_GetObject(first)) != LCircle)
			first = LSelection_GetNext(first);
		if (first == NULL)
		{
			LDialog_AlertBox("Select at least one circle.");
			return;
		}

		double example = LFile_IntUtoMicrons(file, LCircle_GetRadius(LSelection_GetObject(first))) / 3.7;
		char title[160];
		snprintf(title, sizeof(title), "Rounded hexagon - auto: R / 3.7 (first: %.6g um)", example);
		LDialogItem input[] = {{"Corner radius (um), -1 = automatic", "-1"}};
		if (!LDialog_MultiLineInputBox(title, input, 1))
			return;

		char *end;
		double microns = strtod(input[0].value, &end);
		if (*end != '\0' || !isfinite(microns) || microns == 0 ||
		    (microns < 0 && microns != -1) || microns > LFile_IntUtoMicrons(file, WORLD_MAX))
		{
			LDialog_AlertBox("Enter a positive corner radius or -1 for automatic.");
			return;
		}
		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;

		double explicitRadius = microns == -1 ? 0 : LFile_MicronsToIntU(file, microns);
		double minStep = RoundedMinimumPointSpacing(file);
		int skipped = 0;
		while (selection != NULL)
		{
			LObject object = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (object == NULL || LObject_GetShape(object) != LCircle)
				continue;
			LLayer outputLayer = ResolveObjectOutputLayer(cell, &output, object);
			if (outputLayer == NULL)
				continue;
			LPoint center = LCircle_GetCenter(object);
			LCoord size = LCircle_GetRadius(object);
			double radius = microns == -1 ? size / 3.7 : explicitRadius;
			if (radius >= size)
			{
				if (LCircle_New(cell, outputLayer, center, size) == NULL)
					skipped++;
			}
			else if (!CreateRoundedHexagon(cell, outputLayer, center, size, radius, minStep))
				skipped++;
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);
		if (skipped)
			LDialog_AlertBox(LFormat("Skipped %d rounded hexagons that could not be created at 10 nm point spacing.", skipped));
	}

	/* ======================================================================
	 * 6. Object editing, route placement, inspection, and undo macros
	 * ====================================================================== */

	/* Place circle centers on the boundary or on a one-radius parallel route. */
	void PlaceCirclesAlongPolygon(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		if (cell == NULL || selection == NULL)
		{
			LDialog_AlertBox("Select one or more closed shapes.");
			return;
		}

		const char *modes[] = {"Touch from inside", "Center on the boundary", "Touch from outside"};
		int mode = LDialog_PickList("Circle placement", modes, 3, 1);
		if (mode < 0 || mode >= 3)
			return;
		CircleRouteSide side = mode == 0 ? CircleRouteInside :
		                       mode == 2 ? CircleRouteOutside : CircleRouteOnBoundary;

		LDialogItem fields[] = {{"Circle radius (um)", "1.5"}, {"Path spacing (um)", "7.8"}};
		if (!LDialog_MultiLineInputBox("Place circles along a polygon", fields, 2))
			return;

		LFile file = LCell_GetFile(cell);
		LCoord radius, spacing;
		if (!ReadLayoutDistance(file, fields[0].value, &radius) || radius == 0 ||
		    !ReadLayoutDistance(file, fields[1].value, &spacing) || spacing == 0)
		{
			LDialog_AlertBox("Enter a positive circle radius and path spacing.");
			return;
		}
		OutputLayerChoice output;
		if (!ChooseOutputLayer(cell, 1, &output))
			return;

		int created = 0, skipped = 0, invalidRoutes = 0;
		while (selection != NULL)
		{
			LObject polygon = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			LShapeType shape = polygon != NULL ? LObject_GetShape(polygon) : LOtherObject;
			if (polygon == NULL || shape < LBox || shape > LPie || shape == LWire)
			{
				invalidRoutes++;
				continue;
			}

			LLayer layer = ResolveObjectOutputLayer(cell, &output, polygon);
			if (layer == NULL)
				continue;

			LayoutOutline edge = {0}, route = {0};
			int readable = ReadLayoutOutline(polygon, &edge, 0, 0.25, 0);
			CloseLayoutOutline(&edge);
			if (readable && BuildCircleCenterRoute(&edge, &route, side, radius, 0.25))
			{
				int count = PlaceCirclesOnCenterRoute(cell, file, layer, polygon, &route,
				                                      radius, spacing, side, &skipped);
				created += count;
				invalidRoutes += count == 0;
			}
			else
				invalidRoutes++;
			FreeLayoutOutline(&route);
			FreeLayoutOutline(&edge);
		}
		LDisplay_Refresh();
		ReportSkippedOutputLayers(&output);

		if (skipped > 0 || invalidRoutes > 0)
		{
			char message[190];
			snprintf(message, sizeof(message),
			         "Created %d circles. Skipped %d positions and %d objects with no usable route.",
			         created, skipped, invalidRoutes);
			LDialog_AlertBox(message);
		}
	}

	static void ModifySelectedCircleRadii(int isOffset)
	{
		LCell cell = LCell_GetVisible();
		LDialogItem Dialog_Items[1] = {{"", "0"}};
		strcpy(Dialog_Items[0].prompt, isOffset ? "Radius change (um, signed)" : "Target radius (um)");
		if (!LDialog_MultiLineInputBox("Edit selected objects", Dialog_Items, 1))
			return;

		long value = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value));
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			if (selectedObject != NULL && LObject_GetShape(selectedObject) == LCircle)
			{
				long current = LCircle_GetRadius(selectedObject);
				long target = isOffset ? current + value : value;
				if (target > 0 && target <= WORLD_MAX && target != current && RecordMacroObjectEdit(cell, selectedObject))
					LCircle_Set(cell, selectedObject, LCircle_GetCenter(selectedObject), target);
			}
		}
		LDisplay_Refresh();
	}

	void SetSelectedCircleRadii(void) { ModifySelectedCircleRadii(0); }
	void OffsetSelectedCircleRadii(void) { ModifySelectedCircleRadii(1); }

	/* Compare like shapes by their defining coordinates and parameters. */
	static bool ObjectsHaveSameGeometry(LObject object1, LObject object2)
	{
		LShapeType shape = LObject_GetShape(object1);
		if (shape != LObject_GetShape(object2))
			return false;
		switch (shape)
		{
		case LBox:
		{
			LRect r1 = LBox_GetRect(object1);
			LRect r2 = LBox_GetRect(object2);
			return r1.x0 == r2.x0 && r1.x1 == r2.x1 && r1.y0 == r2.y0 && r1.y1 == r2.y1;
		}
		case LCircle:
		{
			LPoint c1 = LCircle_GetCenter(object1), c2 = LCircle_GetCenter(object2);
			return c1.x == c2.x && c1.y == c2.y && LCircle_GetRadius(object1) == LCircle_GetRadius(object2);
		}
		case LPolygon:
		{
			if (LVertex_GetCount(object1) != LVertex_GetCount(object2))
				return false;
			LVertex v1 = LObject_GetVertexList(object1);
			LVertex v2 = LObject_GetVertexList(object2);
			while (v1 != NULL && v2 != NULL)
			{
				LPoint p1 = LVertex_GetPoint(v1), p2 = LVertex_GetPoint(v2);
				if (p1.x != p2.x || p1.y != p2.y)
					return false;
				v1 = LVertex_GetNext(v1);
				v2 = LVertex_GetNext(v2);
			}
			return v1 == NULL && v2 == NULL;
		}
		case LTorus:
		{
			LTorusParams t1, t2;
			return LTorus_GetParams(object1, &t1) == LStatusOK &&
			       LTorus_GetParams(object2, &t2) == LStatusOK &&
			       t1.ptCenter.x == t2.ptCenter.x && t1.ptCenter.y == t2.ptCenter.y &&
			       t1.nInnerRadius == t2.nInnerRadius && t1.nOuterRadius == t2.nOuterRadius &&
			       t1.dStartAngle == t2.dStartAngle && t1.dStopAngle == t2.dStopAngle;
		}
		case LPie:
		{
			LPieParams p1, p2;
			return LPie_GetParams(object1, &p1) == LStatusOK &&
			       LPie_GetParams(object2, &p2) == LStatusOK &&
			       p1.ptCenter.x == p2.ptCenter.x && p1.ptCenter.y == p2.ptCenter.y &&
			       p1.nRadius == p2.nRadius &&
			       p1.dStartAngle == p2.dStartAngle && p1.dStopAngle == p2.dStopAngle;
		}
		default:
			return false;
		}
	}

	void DeleteDuplicateObjects(void)
	{
		LCell cell = LCell_GetVisible();
		size_t count = (size_t)CountSelectedObjects(LSelection_GetList());
		if (count < 2)
			return;
		LObject *objects = malloc(count * sizeof(*objects));
		if (objects == NULL)
		{
			LDialog_AlertBox("Could not read the selection.");
			return;
		}
		size_t i = 0, j;
		LSelection selection;
		for (selection = LSelection_GetList(); selection != NULL; selection = LSelection_GetNext(selection))
			objects[i++] = LSelection_GetObject(selection);

		/* Delete from the end so all preceding objects remain available for comparison. */
		for (i = count; i > 0; i--)
		{
			LObject candidate = objects[i - 1];
			if (candidate == NULL)
				continue;
			for (j = 0; j < i - 1; j++)
			{
				if (objects[j] != NULL && objects[j] != candidate &&
				    ObjectsHaveSameGeometry(objects[j], candidate))
				{
					DeleteMacroObject(cell, candidate);
					break;
				}
			}
		}
		free(objects);
		LDisplay_Refresh();
	}

	void DeleteSelectedObjectsByShape(void)
	{
		LCell cell = LCell_GetVisible();
		const char *Pick_List[] = {
			"LBox", "LCircle", "LWire", "LPolygon", "LTorus",
			"LPie", "LOtherObject", "LObjInstance", "LObjPort", "LObjRuler"};
		int Picked = LDialog_PickList("Select Deleted Element", Pick_List, 10, 0);
		if (Picked < 0 || Picked >= 10)
			return;

		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LSelection nextSelection = LSelection_GetNext(selection);
			LObject selectedObject = LSelection_GetObject(selection);
			if (selectedObject != NULL && LObject_GetShape(selectedObject) == (LShapeType)Picked)
				DeleteMacroObject(cell, selectedObject);
			selection = nextSelection;
		}
		LDisplay_Refresh();
	}

	void InspectObjectDistanceFromOrigin(void)
	{
		LCell cell = LCell_GetVisible();
		LFile file = LCell_GetFile(cell);
		LPoint zero = LPoint_Set(0, 0);
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			LCoord distance = LObject_DistanceToPoint(selectedObject, zero, file);
			LCoord a = WORLD_MAX + distance;
			double c = 1.0 * distance;
			LDialog_AlertBox(LFormat("distance: %ld, %ld, %ld, %f", distance, WORLD_MAX, a, c));
			selection = LSelection_GetNext(selection);
		}
	}

	void UndoLastMacro(void)
	{
		UndoLastMacroInCell();
	}

	/* ======================================================================
	 * 7. Tangent rings, circle boundaries, and regular contour macros
	 * ====================================================================== */

	static LObject CreateTangentArcTorus(LCell cell, LLayer outputLayer, LPoint center,
	                                     double rad1, double rad2, long innerRadius, long outerRadius)
	{
		double a1 = fabs(fmod(rad1, 2 * M_PI));
		double a2 = fabs(fmod(rad2, 2 * M_PI));
		LTorusParams tParams;
		tParams.ptCenter = center;
		tParams.nInnerRadius = innerRadius;
		tParams.nOuterRadius = outerRadius;
		if (fabs(a1 - a2) > M_PI)
		{
			tParams.dStartAngle = fmax(a1, a2) * 180.0 / M_PI;
			tParams.dStopAngle = fmin(a1, a2) * 180.0 / M_PI;
		}
		else
		{
			tParams.dStartAngle = fmin(a1, a2) * 180.0 / M_PI;
			tParams.dStopAngle = fmax(a1, a2) * 180.0 / M_PI;
		}
		return LTorus_CreateNew(cell, outputLayer, &tParams);
	}

	static void CalculateLineCoefficients(LPoint p1, LPoint p2, double abc[3])
	{
		if (p2.x - p1.x != 0)
		{
			abc[0] = (double)(p2.y - p1.y) / (p1.x - p2.x);
			abc[1] = 1.0;
			abc[2] = ((double)p2.y * p1.x - (double)p1.y * p2.x) / (p2.x - p1.x);
		}
		else
		{
			abc[0] = 1.0;
			abc[1] = 0.0;
			abc[2] = -(double)p1.x;
		}
	}

	/* Convert the two-vertex wire to a line and solve for candidate tangent arc centers. */
	static void CreateWireTangentRings(LCell cell, LLayer outputLayer, LObject object1, LObject object2,
	                                   long radius, long outerRadius)
	{
		LObject circle = LObject_GetShape(object1) == LCircle ? object1 : object2;
		LObject wire = LObject_GetShape(object1) == LWire ? object1 : object2;

		if (LVertex_GetCount(wire) != 2)
		{
			LDialog_AlertBox("Just Support 2 Point Wire");
			return;
		}
		LVertex vertex = LObject_GetVertexList(wire);
		LPoint point1 = LVertex_GetPoint(vertex);
		LPoint point2 = LVertex_GetPoint(LVertex_GetNext(vertex));
		double abc[3];
		CalculateLineCoefficients(point1, point2, abc);
		double a = abc[0], b = abc[1], c = abc[2];

		LPoint center = LCircle_GetCenter(circle);
		double delta = a * center.x + b * center.y + c;
		double rad = fabs(b) < 1e-6 ? 3 * M_PI / 2 : -atan(a / b);
		double distance = fabs(delta) / hypot(a, b);
		long r = LCircle_GetRadius(circle);

		if (distance > r + 2 * radius && r < distance)
		{
			LDialog_AlertBox(LFormat("%fx + %fy + %f = 0", a, b, c));
			LDialog_AlertBox(LFormat("y = %fx + %f", -a / b, -c / b));
			LDialog_AlertBox(LFormat("No root: distance: %f, r + 2 * radius: %ld", distance, r + 2 * radius));
			return;
		}

		double sumR = (double)r + radius;
		double baseRho = delta < 0 ? rad + M_PI / 2 : rad - M_PI / 2;
		double theta = acos((distance - radius) / sumR);
		double rho1 = baseRho - theta;
		double rho2 = baseRho + theta;
		double radLine = delta < 0 ? rad + M_PI / 2 : rad + 3 * M_PI / 2;

		LPoint p1 = LPoint_Set((long)round(center.x + sumR * cos(rho1)), (long)round(center.y + sumR * sin(rho1)));
		LPoint p2 = LPoint_Set((long)round(center.x + sumR * cos(rho2)), (long)round(center.y + sumR * sin(rho2)));
		CreateTangentArcTorus(cell, outputLayer, p1, rho1 + M_PI, radLine, radius, outerRadius);
		CreateTangentArcTorus(cell, outputLayer, p2, rho2 + M_PI, radLine, radius, outerRadius);

		if (r > distance)
		{
			theta = acos((distance + radius) / sumR);
			double rho3 = baseRho - theta;
			double rho4 = baseRho + theta;
			double radLineCross = delta > 0 ? rad + M_PI / 2 : rad + 3 * M_PI / 2;
			LPoint p3 = LPoint_Set((long)round(center.x + sumR * cos(rho3)), (long)round(center.y + sumR * sin(rho3)));
			LPoint p4 = LPoint_Set((long)round(center.x + sumR * cos(rho4)), (long)round(center.y + sumR * sin(rho4)));
			CreateTangentArcTorus(cell, outputLayer, p3, rho3 + M_PI, radLineCross, radius, outerRadius);
			CreateTangentArcTorus(cell, outputLayer, p4, rho4 + M_PI, radLineCross, radius, outerRadius);
		}
	}

	/* Intersect the offset circles to find centers tangent to both source circles. */
	static void CreateCircleTangentRings(LCell cell, LLayer outputLayer, LObject object1, LObject object2,
	                                     long radius, long outerRadius)
	{
		LPoint centerp1 = LCircle_GetCenter(object1);
		LPoint centerp2 = LCircle_GetCenter(object2);
		double R1 = (double)LCircle_GetRadius(object1) + radius;
		double R2 = (double)LCircle_GetRadius(object2) + radius;
		double dx = (double)centerp2.x - (double)centerp1.x;
		double dy = (double)centerp2.y - (double)centerp1.y;
		double d = hypot(dx, dy);

		if (d == 0 || d > R1 + R2 || d < fabs(R1 - R2))
			return;

		double a = (R1 * R1 - R2 * R2 + d * d) / (2 * d);
		double h = sqrt(fmax(0.0, R1 * R1 - a * a));
		double xMid = centerp1.x + a * dx / d;
		double yMid = centerp1.y + a * dy / d;

		LPoint p1 = LPoint_Set((long)round(xMid + h * dy / d), (long)round(yMid - h * dx / d));
		LPoint p2 = LPoint_Set((long)round(xMid - h * dy / d), (long)round(yMid + h * dx / d));
		CreateTangentArcTorus(cell, outputLayer, p1, CalculatePolarAngle(p1, centerp1),
		                      CalculatePolarAngle(p1, centerp2), radius, outerRadius);
		CreateTangentArcTorus(cell, outputLayer, p2, CalculatePolarAngle(p2, centerp1),
		                      CalculatePolarAngle(p2, centerp2), radius, outerRadius);
	}

	void DrawTangentRing(void)
	{
		LCell cell = LCell_GetVisible();
		LLayer outputLayer = PickOutputLayer(cell);
		if (outputLayer == NULL)
			return;

		LSelection selection = LSelection_GetList();
		if (CountSelectedObjects(selection) != 2)
		{
			LDialog_AlertBox("Just Support 2 Object");
			return;
		}
		LObject object1 = LSelection_GetObject(selection);
		LObject object2 = LSelection_GetObject(LSelection_GetNext(selection));

		LDialogItem Dialog_Items[2] = {{"Tangent Circle InnerRadius (um)", "1"},
		                               {"Ring width (um)", "1"}};
		if (!LDialog_MultiLineInputBox("Tangent Circle Radius", Dialog_Items, 2))
			return;

		LFile file = LCell_GetFile(cell);
		/* Keep 10 nm inner clearance margin for overlapping tangent arcs. */
		long radius = LFile_MicronsToIntU(file, atof(Dialog_Items[0].value)) + LFile_MicronsToIntU(file, 0.01);
		long outerRadius = radius + LFile_MicronsToIntU(file, atof(Dialog_Items[1].value));
		LShapeType s1 = LObject_GetShape(object1), s2 = LObject_GetShape(object2);

		if (s1 == LCircle && s2 == LCircle)
			CreateCircleTangentRings(cell, outputLayer, object1, object2, radius, outerRadius);
		else if ((s1 == LCircle && s2 == LWire) || (s1 == LWire && s2 == LCircle))
			CreateWireTangentRings(cell, outputLayer, object1, object2, radius, outerRadius);
		LDisplay_Refresh();
	}

	/* Use the number of nearby circles to identify sites on the edge of the array. */
	static void SelectBoundaryCirclesByNeighborCount(LSelection selection, long search_radius)
	{
		int objectNum = CountSelectedObjects(selection);
		if (objectNum <= 0)
			return;
		LObject *objects = (LObject *)malloc((size_t)objectNum * sizeof(LObject));
		LPoint *centers = (LPoint *)malloc((size_t)objectNum * sizeof(LPoint));
		if (!objects || !centers)
		{
			free(objects);
			free(centers);
			return;
		}

		int i, j;
		LSelection cur = selection;
		for (i = 0; i < objectNum; i++, cur = LSelection_GetNext(cur))
		{
			objects[i] = LSelection_GetObject(cur);
			if (!objects[i] || LObject_GetShape(objects[i]) != LCircle)
			{
				free(objects);
				free(centers);
				return;
			}
			centers[i] = LCircle_GetCenter(objects[i]);
		}

		LSelection_DeselectAll();
		double r2 = (double)search_radius * (double)search_radius;
		for (i = 0; i < objectNum; i++)
		{
			int counter = 0;
			for (j = 0; j < objectNum && counter < 7; j++)
			{
				if (DistanceSquaredBetweenPoints(centers[i], centers[j]) < r2)
					counter++;
			}
			if (counter < 7)
				LSelection_AddObject(objects[i]);
		}
		free(objects);
		free(centers);
		LDisplay_Refresh();
	}

	void SelectBoundaryCircles(void)
	{
		LCell cell = LCell_GetVisible();
		if (!cell)
			return;
		LDialogItem Dialog_Items[1] = {{"Radius (um) (Inf)", "0"}};
		if (!LDialog_MultiLineInputBox("Select boundary circles", Dialog_Items, 1))
			return;
		long search_radius = LFile_MicronsToIntU(LCell_GetFile(cell), atof(Dialog_Items[0].value));
		SelectBoundaryCirclesByNeighborCount(LSelection_GetList(), search_radius);
	}

	static bool FindNextBoundaryCircle(LObject *orderedObjects, int orderedObjectNum,
	                                   LObject *objects, int objectNum,
	                                   double minDist2, double maxDist2)
	{
		if (orderedObjectNum > objectNum)
			return false;
		if (orderedObjectNum == objectNum)
		{
			double d2 = DistanceSquaredBetweenPoints(LCircle_GetCenter(orderedObjects[0]),
			                                         LCircle_GetCenter(orderedObjects[orderedObjectNum - 1]));
			return d2 > minDist2 && d2 < maxDist2;
		}
		int i, j;
		LPoint center1 = LCircle_GetCenter(orderedObjects[orderedObjectNum - 1]);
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
			double d2 = DistanceSquaredBetweenPoints(center1, center2);
			if (d2 > minDist2 && d2 < maxDist2)
			{
				orderedObjects[orderedObjectNum] = objects[i];
				if (FindNextBoundaryCircle(orderedObjects, orderedObjectNum + 1,
				                           objects, objectNum, minDist2, maxDist2))
					return true;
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

	static void PublishBoundaryHelpers(LCell cell, const LPoint *centers, int count, LCoord radius)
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

	static LObject *ReadBoundaryCircleSelection(int *count)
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
			area += OutlineCross(OutlineSubtract(centers[i], centers[0]), OutlineSubtract(centers[i + 1], centers[0]));
		double side = area > 0 ? 1 : -1;
		/* Consecutive helpers that nearly coincide mark an inset lattice
		   site. Bridge its two neighbors, including across the array seam. */
		for (i = 0; i < count; i++)
			if (!FitBoundaryBridge(centers[i], centers[(i + 1) % count], side, a, b, innerRadius, outerRadius, &bridges[i]))
				return 0;
		for (i = 0; i < count; i++)
			if (OutlineDistance(bridges[(i + count - 1) % count].center, bridges[i].center) >= 0.9 * pitch)
				centers[used++] = centers[i];
		if (used < 3)
			return 0;
		if (used != count)
			for (i = 0; i < used; i++)
				if (!FitBoundaryBridge(centers[i], centers[(i + 1) % used], side, a, b, innerRadius, outerRadius, &bridges[i]))
					return 0;
		for (i = 0; i < used; i++)
		{
			BoundaryBridge prev = bridges[(i + used - 1) % used], next = bridges[i];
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
			if (!n || OutlineDistance(q, outline->points[n - 1]) >= spacing)
				outline->points[n++] = q;
		}
		while (n > 1 && OutlineDistance(outline->points[n - 1], outline->points[0]) < spacing)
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
		DPoint *centers = malloc((size_t)count * sizeof(*centers));
		BoundaryBridge *bridges = malloc((size_t)count * sizeof(*bridges));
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
				points = malloc((size_t)outline.count * sizeof(*points));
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

	static void OrderRegularBoundary(LLayer outputLayer, LObject *objects, int objectNum,
	                                 long innerDistance, long outerDistance, long referenceRadius,
	                                 long RoundRadius, LPoint *helperCenters)
	{
		/* Put the bottom-left circle first. */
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

		double minDistance = WORLD_MAX;
		LPoint firstCenter = LCircle_GetCenter(objects[0]);
		for (i = 1; i < objectNum; i++)
		{
			double distance = DistanceBetweenPoints(firstCenter, LCircle_GetCenter(objects[i]));
			if (distance < minDistance)
				minDistance = distance;
		}
		double searchMin = fmax(0.0, minDistance - 100.0);
		double searchMax = minDistance + 100.0;

		LObject *orderedObjects = (LObject *)malloc((size_t)objectNum * sizeof(LObject));
		if (!orderedObjects)
		{
			LDialog_AlertBox("Could not allocate the circle order.");
			return;
		}
		orderedObjects[0] = objects[0];
		if (FindNextBoundaryCircle(orderedObjects, 1, objects, objectNum,
		                           searchMin * searchMin, searchMax * searchMax))
			CreateRegularContour(outputLayer, orderedObjects, objectNum, innerDistance, outerDistance,
			                     referenceRadius, (long)minDistance, RoundRadius, helperCenters);
		else
			LDialog_MsgBox("Order Fail");
		free(orderedObjects);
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

	/* Experimental AH quarter and P2 BAR builders depend on BuildRegularContour
	   and CreateBoundaryHelperLayer defined above. */
#include "Ledit_ExperimentalAH.h"
#include "Ledit_P2Bar.h"
#include "Ledit_ExtendHex.h"
#include "Ledit_BoundarySnap.h"

	/* ======================================================================
	 * Undoable wrappers, menus, and macro registration
	 * ====================================================================== */

	DEFINE_UNDOABLE_MACRO(UndoableAlignSelection, AlignSelection, "Align Selection")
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
	DEFINE_UNDOABLE_MACRO(UndoableDrawRegularPolygonBySideLength, DrawRegularPolygonBySideLength, "Draw Polygon by Side Length")
	DEFINE_UNDOABLE_MACRO(UndoableDrawRegularPolygonByCircumradius, DrawRegularPolygonByCircumradius, "Draw Polygon by Circumradius")
	DEFINE_UNDOABLE_MACRO(UndoableDrawEllipsePolygon, DrawEllipsePolygon, "Draw Ellipse")
	DEFINE_UNDOABLE_MACRO(UndoableDrawCircleAtSelectionCenter, DrawCircleAtSelectionCenter, "Draw Center Circle")
	DEFINE_UNDOABLE_MACRO(UndoableConvertSelectionToCircles, ConvertSelectionToCircles, "Convert to Circles")
	DEFINE_UNDOABLE_MACRO(UndoableConvertSelectionToCirclesLegacy, ConvertSelectionToCirclesLegacy, "Convert to Circles")
	DEFINE_UNDOABLE_MACRO(UndoableConvertCirclesToRegularPolygons, ConvertCirclesToRegularPolygons, "Convert to Regular Polygons")
	DEFINE_UNDOABLE_MACRO(UndoableExtendRoundedHexagon, ExtendRoundedHexagon, "Extend Rounded Hexagon")
	DEFINE_UNDOABLE_MACRO(UndoableConvertCirclesToRoundedHexagons, ConvertCirclesToRoundedHexagons, "Convert to Rounded Hexagons")
	DEFINE_UNDOABLE_MACRO(UndoableRoundSelectedCorners, RoundSelectedCorners, "Round Selected Corners")
	DEFINE_UNDOABLE_MACRO(UndoableRoundP2BarCorners, RoundP2BarCorners, "Round P2 BAR Corners")
	DEFINE_UNDOABLE_MACRO(UndoableSetSelectedCircleRadii, SetSelectedCircleRadii, "Set Circle Radii")
	DEFINE_UNDOABLE_MACRO(UndoableOffsetSelectedCircleRadii, OffsetSelectedCircleRadii, "Offset Circle Radii")
	DEFINE_UNDOABLE_MACRO(UndoableDeleteDuplicateObjects, DeleteDuplicateObjects, "Delete Duplicates")
	DEFINE_UNDOABLE_MACRO(UndoableDeleteSelectedObjectsByShape, DeleteSelectedObjectsByShape, "Delete Objects by Shape")
	DEFINE_UNDOABLE_MACRO(UndoablePlaceCirclesAlongPolygon, PlaceCirclesAlongPolygon, "Place Circles Along Polygon")
	DEFINE_UNDOABLE_MACRO(UndoableScaleSelectionAroundObjectCenters, ScaleSelectionAroundObjectCenters, "Scale About Object Centers")
	DEFINE_UNDOABLE_MACRO(UndoableScaleSelectionAroundPoint, ScaleSelectionAroundPoint, "Scale About Point")
	DEFINE_UNDOABLE_MACRO(UndoableDrawTangentRing, DrawTangentRing, "Draw Tangent Ring")
	DEFINE_UNDOABLE_MACRO(UndoableDrawRegularBoundary, DrawRegularBoundary, "Draw Regular Boundary")
	DEFINE_UNDOABLE_MACRO(UndoableDrawArbitraryCircleBoundary, DrawArbitraryCircleBoundary, "Draw Arbitrary Circle Boundary")
	DEFINE_UNDOABLE_MACRO(UndoableSnapShapesToOuterBoundary, SnapShapesToOuterBoundary, "Snap to Outer Boundary")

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

	void RegularPolygonMenu(void)
	{
		const char *choices[] = {"By side length", "By circumradius"};
		switch (LDialog_PickList("Regular polygon", choices, 2, 0))
		{
		case 0: UndoableDrawRegularPolygonBySideLength(); break;
		case 1: UndoableDrawRegularPolygonByCircumradius(); break;
		}
	}

	void ScaleSelectionMenu(void)
	{
		const char *choices[] = {"Individual object centers", "Common point"};
		switch (LDialog_PickList("Scale copies", choices, 2, 0))
		{
		case 0: UndoableScaleSelectionAroundObjectCenters(); break;
		case 1: UndoableScaleSelectionAroundPoint(); break;
		}
	}

	void RadiusMenu(void)
	{
		const char *choices[] = {"Set radius", "Add signed offset"};
		switch (LDialog_PickList("Circle radius", choices, 2, 0))
		{
		case 0: UndoableSetSelectedCircleRadii(); break;
		case 1: UndoableOffsetSelectedCircleRadii(); break;
		}
	}

	void InspectionMenu(void)
	{
		const char *choices[] = {"Smallest shapes by area", "Small polygon corners", "Distance from origin"};
		switch (LDialog_PickList("Inspect current cell", choices, 3, 0))
		{
		case 0: FindSmallShapes(); break;
		case 1: FindSmallCorners(); break;
		case 2: InspectObjectDistanceFromOrigin(); break;
		}
	}

	void RegisterLeditMacros(void)
	{
#if LEDIT_LEGACY_MENU
		LMacro_Register("Align_Selection", "UndoableAlignSelection");
		LMacro_Register("Approximate_Circle", "UndoableConvertSelectionToCircles");
		LMacro_Register("Approximate_Circle_Sample", "UndoableConvertSelectionToCirclesLegacy");
		LMacro_Register("Array_By_Edge_Distance_One_Dimension", "UndoableCreateLinearArrayByEdgeSpacing");
		LMacro_Register("Array_By_Offset_One_Dimension", "UndoableCreateLinearArrayByOffset");
		LMacro_Register("Array_By_Ring_Set_Distance", "UndoableCreateRingArrayBySpacing");
		LMacro_Register("Array_By_Ring_Set_Rad", "UndoableCreateRingArrayByAngle");
		LMacro_Register("Array_In_Object_By_Distance_Hexagon", "UndoableFillShapeWithHexagonalArray");
		LMacro_Register("Array_In_Object_By_Ring", "UndoableFillShapeWithConcentricRings");
		LMacro_Register("Batch_Cell_Bias", "BatchCellBias");
		LMacro_Register("Build_AH_Quarter", "BuildAHQuarter");
		LMacro_Register("Build_P2_BAR", "BuildP2Bar");
		LMacro_Register("Cell_Hierarchy", "CellHierarchyTools");
		LMacro_Register("Clear_All_Shape_Properties", "ClearAllShapeProperties");
		LMacro_Register("Conversion_To_Polygon", "UndoableConvertCirclesToRegularPolygons");
		LMacro_Register("Conversion_To_Rounded_Hexagon", "UndoableConvertCirclesToRoundedHexagons");
		LMacro_Register("Diffusion_Selected_Object_By_Offset", "UndoableCopySelectionByRadialOffset");
		LMacro_Register("Diffusion_Selected_Object_By_Radius", "UndoableCopySelectionToRadius");
		LMacro_Register("Draw_Arbitrary_Circle_Boundary", "UndoableDrawArbitraryCircleBoundary");
		LMacro_Register("Draw_Circle_At_Shape_Center", "UndoableDrawCircleAtSelectionCenter");
		LMacro_Register("Draw_Ellipse", "UndoableDrawEllipsePolygon");
		LMacro_Register("Draw_Polygon_By_Edge_Length", "UndoableDrawRegularPolygonBySideLength");
		LMacro_Register("Draw_Polygon_By_Radius", "UndoableDrawRegularPolygonByCircumradius");
		LMacro_Register("Draw_Regular_Boundary", "UndoableDrawRegularBoundary");
		LMacro_Register("Draw_Tangent_Ring", "UndoableDrawTangentRing");
		LMacro_Register("Export_Polygon_Points", "ExportPolygonPoints");
		LMacro_Register("Extend_Rounded_Hexagon", "UndoableExtendRoundedHexagon");
		LMacro_Register("Find_Small_Corners", "FindSmallCorners");
		LMacro_Register("Find_Small_Shapes", "FindSmallShapes");
		LMacro_Register("Inspect_Object_Distance_From_Origin", "InspectObjectDistanceFromOrigin");
		LMacro_Register("Mirror_Objects_By_Point_And_Rad", "UndoableMirrorSelectionAcrossLine");
		LMacro_Register("Modify_Delete_Duplicates", "UndoableDeleteDuplicateObjects");
		LMacro_Register("Modify_Delete_Objects_By_Type", "UndoableDeleteSelectedObjectsByShape");
		LMacro_Register("Modify_Selected_Object_Offset", "UndoableOffsetSelectedCircleRadii");
		LMacro_Register("Modify_Selected_Object_Union_Size", "UndoableSetSelectedCircleRadii");
		LMacro_Register("Rotate_Objects_By_Point", "UndoableRotateSelectionAboutPoint");
		LMacro_Register("Round_P2_BAR_Corners", "UndoableRoundP2BarCorners");
		LMacro_Register("Round_Selected_Corners", "UndoableRoundSelectedCorners");
		LMacro_Register("Route_Circle", "UndoablePlaceCirclesAlongPolygon");
		LMacro_Register("Scale_Selected_Object_By_Object_Center", "UndoableScaleSelectionAroundObjectCenters");
		LMacro_Register("Scale_Selected_Object_Set_Center", "UndoableScaleSelectionAroundPoint");
		LMacro_Register("Select_Boundary_Circles", "SelectBoundaryCircles");
		LMacro_Register("Snap_To_Outer_Boundary", "UndoableSnapShapesToOuterBoundary");
		LMacro_Register("Undo_Last_Macro", "UndoLastMacro");
#else
		LMacro_Register("Align_Selection", "UndoableAlignSelection");
		LMacro_Register("Approximate_Circle", "UndoableConvertSelectionToCircles");
		LMacro_Register("Batch_Cell_Bias", "BatchCellBias");
		LMacro_Register("Build_AH_Quarter", "BuildAHQuarter");
		LMacro_Register("Build_P2_BAR", "BuildP2Bar");
		LMacro_Register("Cell_Hierarchy", "CellHierarchyTools");
		LMacro_Register("Clear_All_Shape_Properties", "ClearAllShapeProperties");
		LMacro_Register("Conversion_To_Polygon", "UndoableConvertCirclesToRegularPolygons");
		LMacro_Register("Conversion_To_Rounded_Hexagon", "UndoableConvertCirclesToRoundedHexagons");
		LMacro_Register("Create_Array", "ArrayMenu");
		LMacro_Register("Draw_Arbitrary_Circle_Boundary", "UndoableDrawArbitraryCircleBoundary");
		LMacro_Register("Draw_Circle_At_Shape_Center", "UndoableDrawCircleAtSelectionCenter");
		LMacro_Register("Draw_Ellipse", "UndoableDrawEllipsePolygon");
		LMacro_Register("Draw_Regular_Boundary", "UndoableDrawRegularBoundary");
		LMacro_Register("Draw_Regular_Polygon", "RegularPolygonMenu");
		LMacro_Register("Draw_Tangent_Ring", "UndoableDrawTangentRing");
		LMacro_Register("Edit_Circle_Radius", "RadiusMenu");
		LMacro_Register("Export_Polygon_Points", "ExportPolygonPoints");
		LMacro_Register("Extend_Rounded_Hexagon", "UndoableExtendRoundedHexagon");
		LMacro_Register("Inspect_Layout", "InspectionMenu");
		LMacro_Register("Modify_Delete_Duplicates", "UndoableDeleteDuplicateObjects");
		LMacro_Register("Modify_Delete_Objects_By_Type", "UndoableDeleteSelectedObjectsByShape");
		LMacro_Register("Round_P2_BAR_Corners", "UndoableRoundP2BarCorners");
		LMacro_Register("Round_Selected_Corners", "UndoableRoundSelectedCorners");
		LMacro_Register("Route_Circle", "UndoablePlaceCirclesAlongPolygon");
		LMacro_Register("Scale_Selection", "ScaleSelectionMenu");
		LMacro_Register("Select_Boundary_Circles", "SelectBoundaryCircles");
		LMacro_Register("Snap_To_Outer_Boundary", "UndoableSnapShapesToOuterBoundary");
		LMacro_Register("Transform_Selection", "TransformMenu");
		LMacro_Register("Undo_Last_Macro", "UndoLastMacro");
#endif
	}
} /* End of LeditMacros. */

RegisterLeditMacros();
