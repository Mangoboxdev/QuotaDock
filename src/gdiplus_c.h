#ifndef GDIPLUS_C_H
#define GDIPLUS_C_H

/* Minimal, pure-C11 bindings to Windows GDI+ Flat API (gdiplus.dll).
   Avoids C++ headers so the project compiles cleanly with pure C (`gcc -std=c11`). */

#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int GpStatus;
typedef uint32_t ARGB;
typedef float REAL;

typedef struct GpGraphics     GpGraphics;
typedef struct GpBrush        GpBrush;
typedef struct GpSolidFill    GpSolidFill;
typedef struct GpPen          GpPen;
typedef struct GpPath         GpPath;
typedef struct GpFontFamily   GpFontFamily;
typedef struct GpFont         GpFont;
typedef struct GpStringFormat GpStringFormat;
typedef struct GpImage        GpImage;
typedef struct GpBitmap       GpBitmap;
typedef struct GpMatrix       GpMatrix;

typedef struct {
    UINT32 GdiplusVersion;
    void  *DebugEventCallback;
    BOOL   SuppressBackgroundThread;
    BOOL   SuppressExternalCodecs;
} GdiplusStartupInput;

typedef struct {
    REAL X;
    REAL Y;
    REAL Width;
    REAL Height;
} RectF;

typedef struct {
    REAL X;
    REAL Y;
} PointF;

typedef struct {
    CLSID  Clsid;
    GUID   FormatID;
    WCHAR *CodecName;
    WCHAR *DllName;
    WCHAR *FormatDescription;
    WCHAR *FilenameExtension;
    WCHAR *MimeType;
    DWORD  Flags;
    DWORD  Version;
    DWORD  SigCount;
    DWORD  SigSize;
    BYTE  *SigPattern;
    BYTE  *SigMask;
} ImageCodecInfo;

#define GDIP_OK                         0
#define PixelFormat32bppPARGB           0x000E200B
#define SmoothingModeAntiAlias          4
#define SmoothingModeHighQuality        2
#define PixelOffsetModeHighQuality      2
#define PixelOffsetModeHalf             4
#define TextRenderingHintAntiAlias      4
#define TextRenderingHintAntiAliasGridFit 3
#define CompositingQualityHighQuality   2
#define InterpolationModeHighQualityBicubic 7

#define UnitWorld   0
#define UnitPixel   2

#define FontStyleRegular 0
#define FontStyleBold    1

#define LineCapFlat     0
#define LineCapRound    2
#define DashCapRound    2

#define DashStyleSolid  0
#define DashStyleCustom 5

#define FillModeAlternate 0
#define FillModeWinding   1

#define StringAlignmentNear   0
#define StringAlignmentCenter 1
#define StringAlignmentFar    2

#define StringTrimmingEllipsisCharacter 3
#define StringFormatFlagsNoWrap         0x00001000

#define MatrixOrderPrepend 0
#define MatrixOrderAppend  1
#define CombineModeReplace 0

static inline ARGB gdip_argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return ((ARGB)a << 24) | ((ARGB)r << 16) | ((ARGB)g << 8) | (ARGB)b;
}

/* Startup / Shutdown */
GpStatus WINAPI GdiplusStartup(ULONG_PTR *token, const GdiplusStartupInput *input, void *output);
void     WINAPI GdiplusShutdown(ULONG_PTR token);

/* Bitmap / Graphics */
GpStatus WINAPI GdipCreateBitmapFromScan0(INT width, INT height, INT stride, INT format, BYTE *scan0, GpBitmap **bitmap);
GpStatus WINAPI GdipGetImageGraphicsContext(GpImage *image, GpGraphics **graphics);
GpStatus WINAPI GdipDisposeImage(GpImage *image);
GpStatus WINAPI GdipDeleteGraphics(GpGraphics *graphics);

GpStatus WINAPI GdipGraphicsClear(GpGraphics *graphics, ARGB color);
GpStatus WINAPI GdipSetSmoothingMode(GpGraphics *graphics, INT smoothingMode);
GpStatus WINAPI GdipSetPixelOffsetMode(GpGraphics *graphics, INT pixelOffsetMode);
GpStatus WINAPI GdipSetTextRenderingHint(GpGraphics *graphics, INT mode);
GpStatus WINAPI GdipSetCompositingQuality(GpGraphics *graphics, INT compositingQuality);
GpStatus WINAPI GdipSetInterpolationMode(GpGraphics *graphics, INT interpolationMode);

/* Transforms & Clipping */
GpStatus WINAPI GdipTranslateWorldTransform(GpGraphics *graphics, REAL dx, REAL dy, INT order);
GpStatus WINAPI GdipScaleWorldTransform(GpGraphics *graphics, REAL sx, REAL sy, INT order);
GpStatus WINAPI GdipResetWorldTransform(GpGraphics *graphics);
GpStatus WINAPI GdipSetClipRect(GpGraphics *graphics, REAL x, REAL y, REAL width, REAL height, INT combineMode);
GpStatus WINAPI GdipResetClip(GpGraphics *graphics);

/* Brushes & Pens */
GpStatus WINAPI GdipCreateSolidFill(ARGB color, GpSolidFill **brush);
GpStatus WINAPI GdipSetSolidFillColor(GpSolidFill *brush, ARGB color);
GpStatus WINAPI GdipDeleteBrush(GpBrush *brush);

GpStatus WINAPI GdipCreatePen1(ARGB color, REAL width, INT unit, GpPen **pen);
GpStatus WINAPI GdipSetPenStartCap(GpPen *pen, INT startCap);
GpStatus WINAPI GdipSetPenEndCap(GpPen *pen, INT endCap);
GpStatus WINAPI GdipSetPenDashCap197819(GpPen *pen, INT dashCap);
GpStatus WINAPI GdipSetPenDashStyle(GpPen *pen, INT dashStyle);
GpStatus WINAPI GdipSetPenDashArray(GpPen *pen, const REAL *dash, INT count);
GpStatus WINAPI GdipDeletePen(GpPen *pen);

/* Primitives */
GpStatus WINAPI GdipDrawArc(GpGraphics *graphics, GpPen *pen, REAL x, REAL y, REAL width, REAL height, REAL startAngle, REAL sweepAngle);
GpStatus WINAPI GdipDrawEllipse(GpGraphics *graphics, GpPen *pen, REAL x, REAL y, REAL width, REAL height);
GpStatus WINAPI GdipFillEllipse(GpGraphics *graphics, GpBrush *brush, REAL x, REAL y, REAL width, REAL height);
GpStatus WINAPI GdipDrawLine(GpGraphics *graphics, GpPen *pen, REAL x1, REAL y1, REAL x2, REAL y2);
GpStatus WINAPI GdipFillRectangle(GpGraphics *graphics, GpBrush *brush, REAL x, REAL y, REAL width, REAL height);

/* Paths */
GpStatus WINAPI GdipCreatePath(INT brushMode, GpPath **path);
GpStatus WINAPI GdipDeletePath(GpPath *path);
GpStatus WINAPI GdipStartPathFigure(GpPath *path);
GpStatus WINAPI GdipClosePathFigure(GpPath *path);
GpStatus WINAPI GdipAddPathLine(GpPath *path, REAL x1, REAL y1, REAL x2, REAL y2);
GpStatus WINAPI GdipAddPathBezier(GpPath *path, REAL x1, REAL y1, REAL x2, REAL y2, REAL x3, REAL y3, REAL x4, REAL y4);
GpStatus WINAPI GdipAddPathArc(GpPath *path, REAL x, REAL y, REAL width, REAL height, REAL startAngle, REAL sweepAngle);
GpStatus WINAPI GdipFillPath(GpGraphics *graphics, GpBrush *brush, GpPath *path);
GpStatus WINAPI GdipDrawPath(GpGraphics *graphics, GpPen *pen, GpPath *path);

/* Fonts & Text */
GpStatus WINAPI GdipCreateFontFamilyFromName(const WCHAR *name, void *fontCollection, GpFontFamily **fontFamily);
GpStatus WINAPI GdipDeleteFontFamily(GpFontFamily *fontFamily);
GpStatus WINAPI GdipCreateFont(const GpFontFamily *fontFamily, REAL emSize, INT style, INT unit, GpFont **font);
GpStatus WINAPI GdipDeleteFont(GpFont *font);

GpStatus WINAPI GdipCreateStringFormat(INT formatAttributes, LANGID language, GpStringFormat **format);
GpStatus WINAPI GdipDeleteStringFormat(GpStringFormat *format);
GpStatus WINAPI GdipSetStringFormatAlign(GpStringFormat *format, INT align);
GpStatus WINAPI GdipSetStringFormatLineAlign(GpStringFormat *format, INT align);
GpStatus WINAPI GdipSetStringFormatTrimming(GpStringFormat *format, INT trimming);
GpStatus WINAPI GdipSetStringFormatFlags(GpStringFormat *format, INT flags);

GpStatus WINAPI GdipDrawString(GpGraphics *graphics, const WCHAR *string, INT length, const GpFont *font, const RectF *layoutRect, const GpStringFormat *stringFormat, const GpBrush *brush);
GpStatus WINAPI GdipMeasureString(GpGraphics *graphics, const WCHAR *string, INT length, const GpFont *font, const RectF *layoutRect, const GpStringFormat *stringFormat, RectF *boundingBox, INT *codepointsFitted, INT *linesFilled);

/* Saving PNG (for preview/verification) */
GpStatus WINAPI GdipGetImageEncodersSize(UINT *numEncoders, UINT *size);
GpStatus WINAPI GdipGetImageEncoders(UINT numEncoders, UINT size, ImageCodecInfo *encoders);
GpStatus WINAPI GdipSaveImageToFile(GpImage *image, const WCHAR *filename, const CLSID *clsidEncoder, const void *encoderParams);

#ifdef __cplusplus
}
#endif

#endif /* GDIPLUS_C_H */
