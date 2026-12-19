// The OpenUI renderer for Slate.
//
//   FAshlarComponentRegistry   component name -> view factory (the standard libraries, plus yours)
//   FAshlarReconciler          keyed render tree -> live widgets, created once per key
//   SAshlarSurface             runtime + reconciler + scrolling host: feed it text as it streams
//   UAshlarWidget              the surface for UMG and Blueprints
//   AAshlarPanelActor          the surface on a world-space panel
#pragma once

#include "CoreMinimal.h"

ASHLARRENDERER_API DECLARE_LOG_CATEGORY_EXTERN(LogAshlarRenderer, Log, All);
