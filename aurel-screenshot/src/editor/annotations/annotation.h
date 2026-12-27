/* Copyright 2026 Aurel contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

typedef enum {
  AUREL_ANNOTATION_PEN,
  AUREL_ANNOTATION_HIGHLIGHTER,
  AUREL_ANNOTATION_RECTANGLE,
  AUREL_ANNOTATION_ELLIPSE,
  AUREL_ANNOTATION_LINE,
  AUREL_ANNOTATION_ARROW
} AurelAnnotationType;

typedef struct {
  gdouble x;
  gdouble y;
} AurelPoint;

typedef struct {
  AurelAnnotationType type;
  GArray *points;
  gdouble x1, y1, x2, y2;
  GdkRGBA color;
  gdouble width;
} AurelAnnotation;

typedef struct {
  GPtrArray *items;
  gint selected;
} AurelAnnotationModel;

AurelAnnotationModel *aurel_annotation_model_new (void);
void aurel_annotation_model_free (AurelAnnotationModel *model);
AurelAnnotation *aurel_annotation_new (AurelAnnotationType type,
                                       const GdkRGBA *color,
                                       gdouble width,
                                       gdouble x,
                                       gdouble y);
void aurel_annotation_free (AurelAnnotation *annotation);
void aurel_annotation_model_add (AurelAnnotationModel *model,
                                AurelAnnotation *annotation);
AurelAnnotationModel *aurel_annotation_model_clone (AurelAnnotationModel *model);
gint aurel_annotation_model_hit_test (AurelAnnotationModel *model,
                                      gdouble x,
                                      gdouble y);
void aurel_annotation_get_bounds (AurelAnnotation *annotation,
                                  gdouble *left, gdouble *top,
                                  gdouble *right, gdouble *bottom);

