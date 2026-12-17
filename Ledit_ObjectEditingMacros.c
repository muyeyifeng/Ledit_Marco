/*
 * Scale shapes, edit circle radii, remove matching objects, and place circles along polygon routes.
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
module ObjectEditingMacros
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
#include "Ledit_PolygonCircleRoute.h"
#include "Ledit_Inspection.h"
#include "Ledit_CellTools.h"
#include "Ledit_Scale.h"

	void PlaceCirclesAlongPolygon(void);
	void SetCircleRadius(LObject circle, long target_radius);
	void OffsetSelectedCircleRadii(void);
	bool ObjectsHaveSameGeometry(LObject object1, LObject object2);
	void DeleteDuplicateObjects(void);
	void SetSelectedCircleRadii(void);
	void InspectObjectDistanceFromOrigin(void);
	void RegisterObjectEditingMacros(void);

	/* Place circle centers on the boundary or on a one-radius parallel route. */
	void PlaceCirclesAlongPolygon(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection = LSelection_GetList();
		if (cell == NULL || selection == NULL)
		{
			LDialog_AlertBox("Select one or more polygons.");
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
			if (polygon == NULL || LObject_GetShape(polygon) != LPolygon)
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

	void SetCircleRadius(LObject circle, long target_radius)
	{
		LCell Cell_Now = LCell_GetVisible();
		LLayer LLayer_Now = LObject_GetLayer(Cell_Now, circle);

		LPoint center = LCircle_GetCenter(circle);
		if (target_radius > 0 && target_radius <= WORLD_MAX && target_radius != LCircle_GetRadius(circle) && RecordMacroObjectEdit(Cell_Now, circle))
			LCircle_Set(Cell_Now, circle, center, target_radius);
	}

	void OffsetSelectedCircleRadii(void)
	{
		LCell Cell_Now = LCell_GetVisible();
		LDialogItem Dialog_Items[1] = {{"Radius change (um, signed)", "0"}};
		long radiusChange;

		if (LDialog_MultiLineInputBox("Edit selected objects", Dialog_Items, 1))
		{
			radiusChange = LFile_MicronsToIntU(LCell_GetFile(Cell_Now), atof(Dialog_Items[0].value)); // get the radius_offset
		}
		else
		{
			return;
		}
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			switch (LObject_GetShape(selectedObject))
			{
				long tar_radius;
			case 1: // LCircle
				tar_radius = LCircle_GetRadius(selectedObject) + radiusChange;
				SetCircleRadius(selectedObject, tar_radius);
				break;
			default:
				break;
			}
		}
		LDisplay_Refresh();
	}

	/* Compare like shapes by their defining coordinates and parameters. */
	bool ObjectsHaveSameGeometry(LObject object1, LObject object2)
	{
		if (LObject_GetShape(object1) != LObject_GetShape(object2))
		{
			return false;
		}
		switch (LObject_GetShape(object1))
		{
		case 0: // LBox
		{
			LRect rect1 = LBox_GetRect(object1);
			LRect rect2 = LBox_GetRect(object2);
			return rect1.x0 == rect2.x0 && rect1.x1 == rect2.x1 && rect1.y0 == rect2.y0 && rect1.y1 == rect2.y1;
		}
		case 1: // LCircle
		{
			LPoint center1 = LCircle_GetCenter(object1);
			LCoord r1 = LCircle_GetRadius(object1);
			LPoint center2 = LCircle_GetCenter(object2);
			LCoord r2 = LCircle_GetRadius(object2);
			return center1.x == center2.x && center1.y == center2.y && r1 == r2;
		}
		case 3: // LPolygon
		{
			LVertex vertex1 = LObject_GetVertexList(object1);
			long cnt1 = LVertex_GetCount(object1);
			LVertex vertex2 = LObject_GetVertexList(object2);
			long cnt2 = LVertex_GetCount(object2);
			if (cnt1 != cnt2)
				return false;

			while (vertex1 != NULL)
			{
				LPoint point1 = LVertex_GetPoint(vertex1);
				LPoint point2 = LVertex_GetPoint(vertex2);
				if (point1.x != point2.x || point1.y != point2.y)
					return false;
				vertex1 = LVertex_GetNext(vertex1);
				vertex2 = LVertex_GetNext(vertex2);
			}
			return true;
		}
		case 4: // LTorus
		{
			LTorusParams tParams1;
			LStatus lStatus1 = LTorus_GetParams(object1, &tParams1);

			LTorusParams tParams2;
			LStatus lStatus2 = LTorus_GetParams(object2, &tParams2);
			if (lStatus1 == 0 && lStatus2 == 0)
			{
				return tParams1.ptCenter.x == tParams2.ptCenter.x && tParams1.ptCenter.y == tParams2.ptCenter.y && tParams1.nInnerRadius == tParams2.nInnerRadius && tParams1.nOuterRadius == tParams2.nOuterRadius && tParams1.dStartAngle == tParams2.dStartAngle && tParams1.dStopAngle == tParams2.dStopAngle;
			}
			else
			{
				return false;
			}
		}
		case 5: // LPie
		{
			LPieParams pParams1;
			LStatus lStatus1 = LPie_GetParams(object1, &pParams1);
			LPieParams pParams2;
			LStatus lStatus2 = LPie_GetParams(object2, &pParams2);
			if (lStatus1 == 0 && lStatus2 == 0)
			{
				return pParams1.ptCenter.x == pParams2.ptCenter.x && pParams1.ptCenter.y == pParams2.ptCenter.y && pParams1.nRadius == pParams2.nRadius && pParams1.dStartAngle == pParams2.dStartAngle && pParams1.dStopAngle == pParams2.dStopAngle;
			}
			else
			{
				return false;
			}
		}
		default:
			return false;
		}
	}

	void DeleteDuplicateObjects(void)
	{
		LCell cell = LCell_GetVisible();
		LSelection selection;
		size_t count = 0, i, j;
		for (selection = LSelection_GetList(); selection != NULL; selection = LSelection_GetNext(selection))
			count++;
		if (count < 2)
			return;
		LObject *objects = malloc(count * sizeof(*objects));
		if (objects == NULL)
		{
			LDialog_AlertBox("Could not read the selection.");
			return;
		}
		i = 0;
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

	void SetSelectedCircleRadii(void)
	{
		LCell Cell_Now = LCell_GetVisible();
		LDialogItem Dialog_Items[1] = {{"Target radius (um)", "0"}};
		long tar_radius;

		if (LDialog_MultiLineInputBox("Edit selected objects", Dialog_Items, 1))
		{
			tar_radius = LFile_MicronsToIntU(LCell_GetFile(Cell_Now), atof(Dialog_Items[0].value)); // get the tar_radius
		}
		else
		{
			return;
		}
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			selection = LSelection_GetNext(selection);
			switch (LObject_GetShape(selectedObject))
			{
			case 1: // LCircle
				SetCircleRadius(selectedObject, tar_radius);
				break;
			default:
				break;
			}
		}
		LDisplay_Refresh();
	}

	void DeleteSelectedObjectsByShape(void)
	{
		LCell Cell_Now = LCell_GetVisible();
		/*
		typedef enum {
		LBox,
		LCircle,
		LWire,
		LPolygon,
		LTorus,
		LPie,
		LOtherObject,
		LObjInstance,
		LObjPort,
		LObjRuler
		} LShapeType;
		*/
		/*Declare a buffer to hold all elements of the pick list*/
		const char *Pick_List[] = {
			"LBox",
			"LCircle",
			"LWire",
			"LPolygon",
			"LTorus",
			"LPie",
			"LOtherObject",
			"LObjInstance",
			"LObjPort",
			"LObjRuler"};
		/*Number of elements in the pick list*/
		int Pick_Count = 10;
		/*Index of the item picked by user*/
		int Picked;
		/*Display the pick list with Inverter as the default selection*/
		Picked = LDialog_PickList("Select Deleted Element", Pick_List, Pick_Count, 0);

		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LSelection nextSelection = LSelection_GetNext(selection);
			LObject selectedObject = LSelection_GetObject(selection);

			if (selectedObject != NULL && LObject_GetShape(selectedObject) == (LShapeType)Picked)
			{
				DeleteMacroObject(Cell_Now, selectedObject);
			}

			selection = nextSelection;
		}

		LDisplay_Refresh();
	}

	void InspectObjectDistanceFromOrigin(void)
	{
		LCell Cell_Now = LCell_GetVisible();
		LFile File_Now = LCell_GetFile(Cell_Now);
		LPoint zero = LPoint_Set(0, 0);
		LSelection selection = LSelection_GetList();
		while (selection != NULL)
		{
			LObject selectedObject = LSelection_GetObject(selection);
			LCoord distance = LObject_DistanceToPoint(selectedObject, zero, File_Now);
			LCoord a = WORLD_MAX + distance;
			double c = 1.0 * distance;
			LDialog_AlertBox(LFormat("distance: %ld, %ld, %ld, %f", distance, WORLD_MAX, a, c));
			selection = LSelection_GetNext(selection);
		}
	}

	DEFINE_UNDOABLE_MACRO(UndoableSetSelectedCircleRadii, SetSelectedCircleRadii, "Set Circle Radii")
	DEFINE_UNDOABLE_MACRO(UndoableOffsetSelectedCircleRadii, OffsetSelectedCircleRadii, "Offset Circle Radii")
	DEFINE_UNDOABLE_MACRO(UndoableDeleteDuplicateObjects, DeleteDuplicateObjects, "Delete Duplicates")
	DEFINE_UNDOABLE_MACRO(UndoableDeleteSelectedObjectsByShape, DeleteSelectedObjectsByShape, "Delete Objects by Shape")
	DEFINE_UNDOABLE_MACRO(UndoablePlaceCirclesAlongPolygon, PlaceCirclesAlongPolygon, "Place Circles Along Polygon")
	DEFINE_UNDOABLE_MACRO(UndoableScaleSelectionAroundObjectCenters, ScaleSelectionAroundObjectCenters, "Scale About Object Centers")
	DEFINE_UNDOABLE_MACRO(UndoableScaleSelectionAroundPoint, ScaleSelectionAroundPoint, "Scale About Point")

	void UndoLastMacro(void)
	{
		UndoLastMacroInCell();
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

    void RegisterObjectEditingMacros(void)
    {
#if LEDIT_LEGACY_MENU
        LMacro_Register("Modifiy_Selected_Object_UnionSize_func", "UndoableSetSelectedCircleRadii");
        LMacro_Register("Modifiy_Selected_Object_Offset", "UndoableOffsetSelectedCircleRadii");
        LMacro_Register("Scale_SelectedObject_ByObjectCenter_func", "UndoableScaleSelectionAroundObjectCenters");
        LMacro_Register("Scale_SelectedObject_SetCenter_func", "UndoableScaleSelectionAroundPoint");
        LMacro_Register("TestFunc_func", "InspectObjectDistanceFromOrigin");
        LMacro_Register("Find_Small_Shapes_func", "FindSmallShapes");
        LMacro_Register("Find_Small_Corners_func", "FindSmallCorners");
#else
        LMacro_Register("Scale_Selection_func", "ScaleSelectionMenu");
        LMacro_Register("Edit_Circle_Radius_func", "RadiusMenu");
        LMacro_Register("Inspect_Layout_func", "InspectionMenu");
#endif
        LMacro_Register("Modifiy_Delete_Duplicates_func", "UndoableDeleteDuplicateObjects");
        LMacro_Register("Modifiy_Delete_Objects_ByType_func", "UndoableDeleteSelectedObjectsByShape");
        LMacro_Register("Route_Circle_func", "UndoablePlaceCirclesAlongPolygon");
        LMacro_Register("Undo Last Macro", "UndoLastMacro");
        LMacro_Register("Cell_Hierarchy_func", "CellHierarchyTools");
    }
} /* End of ObjectEditingMacros. */

RegisterObjectEditingMacros();
