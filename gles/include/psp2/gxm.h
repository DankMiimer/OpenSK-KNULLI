#ifndef KES_PSP2_GXM_H
#define KES_PSP2_GXM_H
#include <psp2/types.h>

/* ---- limits and defaults ---- */
#define SCE_GXM_TILE_SIZEX 32u
#define SCE_GXM_TILE_SIZEY 32u
#define SCE_GXM_MAX_VERTEX_ATTRIBUTES 16
#define SCE_GXM_MAX_TEXTURE_UNITS 16
#define SCE_GXM_MAX_UNIFORM_BUFFERS 14
#define SCE_GXM_TEXTURE_ALIGNMENT 16u
#define SCE_GXM_DEPTHSTENCIL_SURFACE_ALIGNMENT 16u
#define SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE (16u << 20)
#define SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE (128u << 10)
#define SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE (16u << 10)
#define SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE (2u << 10)
enum { SCE_GXM_ERROR_INVALID_VALUE = (int)0x805B0001, SCE_GXM_ERROR_INVALID_POINTER = (int)0x805B0002,
       SCE_GXM_ERROR_OUT_OF_MEMORY = (int)0x805B0003 };

/* ---- formats (the layer's own numbers) ---- */
typedef enum SceGxmTextureFormat {
    SCE_GXM_TEXTURE_FORMAT_NONE = 0,
    SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR, SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR,
    SCE_GXM_TEXTURE_FORMAT_UBC4_1RRR, SCE_GXM_TEXTURE_FORMAT_UBC5_00GR,
    SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB,
    SCE_GXM_TEXTURE_FORMAT_U8_1RRR, SCE_GXM_TEXTURE_FORMAT_U8_R111, SCE_GXM_TEXTURE_FORMAT_U8_RRRR,
    SCE_GXM_TEXTURE_FORMAT_F16F16_00GR,
    KES_TEXTURE_FORMATS
} SceGxmTextureFormat;
typedef enum SceGxmColorFormat { SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_FORMAT_F16F16_GR } SceGxmColorFormat;
typedef enum SceGxmColorSurfaceType {
    SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SWIZZLED, SCE_GXM_COLOR_SURFACE_TILED
} SceGxmColorSurfaceType;
typedef enum SceGxmColorSurfaceScaleMode { SCE_GXM_COLOR_SURFACE_SCALE_NONE } SceGxmColorSurfaceScaleMode;
typedef enum SceGxmOutputRegisterSize { SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT } SceGxmOutputRegisterSize;
typedef enum SceGxmOutputRegisterFormat { SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2 } SceGxmOutputRegisterFormat;
typedef enum SceGxmMultisampleMode { SCE_GXM_MULTISAMPLE_NONE } SceGxmMultisampleMode;
typedef enum SceGxmDepthStencilFormat { SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 } SceGxmDepthStencilFormat;
typedef enum SceGxmDepthStencilSurfaceType { SCE_GXM_DEPTH_STENCIL_SURFACE_TILED } SceGxmDepthStencilSurfaceType;
typedef enum SceGxmDepthStencilForceLoadMode { SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED } SceGxmDepthStencilForceLoadMode;
typedef enum SceGxmDepthStencilForceStoreMode { SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED } SceGxmDepthStencilForceStoreMode;
typedef enum SceGxmMemoryAttribFlags { SCE_GXM_MEMORY_ATTRIB_READ = 1, SCE_GXM_MEMORY_ATTRIB_WRITE = 2 } SceGxmMemoryAttribFlags;
typedef enum SceGxmAttributeFormat {
    SCE_GXM_ATTRIBUTE_FORMAT_U8, SCE_GXM_ATTRIBUTE_FORMAT_U8N, SCE_GXM_ATTRIBUTE_FORMAT_S8N, SCE_GXM_ATTRIBUTE_FORMAT_S16,
    SCE_GXM_ATTRIBUTE_FORMAT_S16N, SCE_GXM_ATTRIBUTE_FORMAT_U16N, SCE_GXM_ATTRIBUTE_FORMAT_F16, SCE_GXM_ATTRIBUTE_FORMAT_F32
} SceGxmAttributeFormat;

/* ---- states ---- */
typedef enum SceGxmPrimitiveType { SCE_GXM_PRIMITIVE_TRIANGLES } SceGxmPrimitiveType; /* NO_GL_ALLOW */
typedef enum SceGxmIndexFormat { SCE_GXM_INDEX_FORMAT_U16 } SceGxmIndexFormat;
typedef enum SceGxmIndexSource { SCE_GXM_INDEX_SOURCE_INDEX_16BIT, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT } SceGxmIndexSource;
typedef enum SceGxmCullMode { SCE_GXM_CULL_NONE, SCE_GXM_CULL_CW, SCE_GXM_CULL_CCW } SceGxmCullMode;
typedef enum SceGxmDepthFunc { SCE_GXM_DEPTH_FUNC_LESS_EQUAL, SCE_GXM_DEPTH_FUNC_EQUAL, SCE_GXM_DEPTH_FUNC_ALWAYS } SceGxmDepthFunc;
typedef enum SceGxmDepthWriteMode { SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_DEPTH_WRITE_ENABLED } SceGxmDepthWriteMode;
typedef enum SceGxmStencilFunc { SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_FUNC_NOT_EQUAL } SceGxmStencilFunc;
typedef enum SceGxmStencilOp { SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP } SceGxmStencilOp;
typedef enum SceGxmTwoSidedMode { SCE_GXM_TWO_SIDED_DISABLED, SCE_GXM_TWO_SIDED_ENABLED } SceGxmTwoSidedMode;
typedef enum SceGxmFragmentProgramMode { SCE_GXM_FRAGMENT_PROGRAM_ENABLED, SCE_GXM_FRAGMENT_PROGRAM_DISABLED } SceGxmFragmentProgramMode;
typedef enum SceGxmRegionClipMode { SCE_GXM_REGION_CLIP_NONE, SCE_GXM_REGION_CLIP_OUTSIDE } SceGxmRegionClipMode;
typedef enum SceGxmSceneFlags { SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY = 1, SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY = 2 } SceGxmSceneFlags;
typedef enum SceGxmBlendFunc { SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_ADD } SceGxmBlendFunc;
typedef enum SceGxmBlendFactor {
    SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_SRC_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_DST_COLOR,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR, SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE
} SceGxmBlendFactor;
typedef enum SceGxmColorMask { SCE_GXM_COLOR_MASK_NONE = 0, SCE_GXM_COLOR_MASK_ALL = 15 } SceGxmColorMask;
typedef enum SceGxmTextureFilter { SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR } SceGxmTextureFilter;
typedef enum SceGxmTextureMipFilter { SCE_GXM_TEXTURE_MIP_FILTER_DISABLED, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED } SceGxmTextureMipFilter;
typedef enum SceGxmTextureAddrMode { SCE_GXM_TEXTURE_ADDR_REPEAT, SCE_GXM_TEXTURE_ADDR_CLAMP } SceGxmTextureAddrMode;
typedef enum SceGxmTransferFormat { SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR } SceGxmTransferFormat;
typedef enum SceGxmTransferType { SCE_GXM_TRANSFER_LINEAR } SceGxmTransferType;
typedef enum SceGxmTransferColorKeyMode { SCE_GXM_TRANSFER_COLORKEY_NONE } SceGxmTransferColorKeyMode;
typedef enum SceGxmTransferFlags { SCE_GXM_TRANSFER_FRAGMENT_SYNC = 1 } SceGxmTransferFlags;
typedef enum SceGxmProgramType { SCE_GXM_VERTEX_PROGRAM, SCE_GXM_FRAGMENT_PROGRAM } SceGxmProgramType;
typedef enum SceGxmParameterCategory { SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE, SCE_GXM_PARAMETER_CATEGORY_UNIFORM, SCE_GXM_PARAMETER_CATEGORY_SAMPLER } SceGxmParameterCategory;
typedef enum SceGxmParameterType { /* program_table.py's order */
    SCE_GXM_PARAMETER_TYPE_F32, SCE_GXM_PARAMETER_TYPE_F16, SCE_GXM_PARAMETER_TYPE_C10, SCE_GXM_PARAMETER_TYPE_U32,
    SCE_GXM_PARAMETER_TYPE_S32, SCE_GXM_PARAMETER_TYPE_U16, SCE_GXM_PARAMETER_TYPE_S16, SCE_GXM_PARAMETER_TYPE_U8, SCE_GXM_PARAMETER_TYPE_S8
} SceGxmParameterType;

/* ---- objects ---- */
typedef struct SceGxmContext SceGxmContext;
typedef struct SceGxmRenderTarget SceGxmRenderTarget;
typedef struct SceGxmSyncObject SceGxmSyncObject;
typedef struct SceGxmShaderPatcher SceGxmShaderPatcher;
typedef struct SceGxmRegisteredProgram SceGxmRegisteredProgram;
typedef SceGxmRegisteredProgram *SceGxmShaderPatcherId;
typedef struct SceGxmProgram SceGxmProgram;
typedef struct SceGxmProgramParameter SceGxmProgramParameter;
typedef struct SceGxmVertexProgram SceGxmVertexProgram;
typedef struct SceGxmFragmentProgram SceGxmFragmentProgram;

typedef struct SceGxmTexture { unsigned int w[4]; } SceGxmTexture; /* where, what, size, how it is sampled: gxm_gles.c */
typedef struct SceGxmColorSurface { unsigned int addr; unsigned short width, height, stride; unsigned char format, type; } SceGxmColorSurface;
typedef struct SceGxmDepthStencilSurface { float depth; unsigned char stencil, load, store, valid; } SceGxmDepthStencilSurface;

typedef void(SceGxmDisplayQueueCallback)(const void *data);
typedef struct SceGxmInitializeParams {
    unsigned int flags, displayQueueMaxPendingCount;
    SceGxmDisplayQueueCallback *displayQueueCallback;
    unsigned int displayQueueCallbackDataSize;
    SceSize parameterBufferSize;
} SceGxmInitializeParams;
typedef struct SceGxmContextParams {
    void *hostMem; SceSize hostMemSize;
    void *vdmRingBufferMem; SceSize vdmRingBufferMemSize;
    void *vertexRingBufferMem; SceSize vertexRingBufferMemSize;
    void *fragmentRingBufferMem; SceSize fragmentRingBufferMemSize;
    void *fragmentUsseRingBufferMem; SceSize fragmentUsseRingBufferMemSize; unsigned int fragmentUsseRingBufferOffset;
} SceGxmContextParams;
typedef struct SceGxmRenderTargetParams {
    uint32_t flags;
    uint16_t width, height, scenesPerFrame, multisampleMode;
    uint32_t multisampleLocations;
    SceUID driverMemBlock;
} SceGxmRenderTargetParams;
typedef struct SceGxmShaderPatcherParams {
    void *userData;
    void *(*hostAllocCallback)(void *user, SceSize size);
    void (*hostFreeCallback)(void *user, void *mem);
    void *(*bufferAllocCallback)(void *user, SceSize size);
    void (*bufferFreeCallback)(void *user, void *mem);
    void *bufferMem; SceSize bufferMemSize;
    void *(*vertexUsseAllocCallback)(void *user, SceSize size, unsigned int *offset);
    void (*vertexUsseFreeCallback)(void *user, void *mem);
    void *vertexUsseMem; SceSize vertexUsseMemSize; unsigned int vertexUsseOffset;
    void *(*fragmentUsseAllocCallback)(void *user, SceSize size, unsigned int *offset);
    void (*fragmentUsseFreeCallback)(void *user, void *mem);
    void *fragmentUsseMem; SceSize fragmentUsseMemSize; unsigned int fragmentUsseOffset;
} SceGxmShaderPatcherParams;
typedef struct SceGxmNotification { volatile unsigned int *address; unsigned int value; } SceGxmNotification;
typedef struct SceGxmVertexAttribute { unsigned short streamIndex, offset; unsigned char format, componentCount; unsigned short regIndex; } SceGxmVertexAttribute;
typedef struct SceGxmVertexStream { unsigned short stride, indexSource; } SceGxmVertexStream;
typedef struct SceGxmBlendInfo { unsigned char colorMask, colorFunc : 4, alphaFunc : 4, colorSrc : 4, colorDst : 4, alphaSrc : 4, alphaDst : 4; } SceGxmBlendInfo;

/* ---- functions ---- */
int sceGxmInitialize(const SceGxmInitializeParams *p);
int sceGxmTerminate(void);
int sceGxmMapMemory(void *base, SceSize size, unsigned int attr);
int sceGxmUnmapMemory(void *base);
int sceGxmMapVertexUsseMemory(void *base, SceSize size, unsigned int *offset);
int sceGxmUnmapVertexUsseMemory(void *base);
int sceGxmMapFragmentUsseMemory(void *base, SceSize size, unsigned int *offset);
int sceGxmUnmapFragmentUsseMemory(void *base);
int sceGxmCreateContext(const SceGxmContextParams *p, SceGxmContext **ctx);
int sceGxmDestroyContext(SceGxmContext *ctx);
void sceGxmFinish(SceGxmContext *ctx);
volatile unsigned int *sceGxmGetNotificationRegion(void);
int sceGxmNotificationWait(const SceGxmNotification *n);
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams *p, SceGxmRenderTarget **rt);
int sceGxmDestroyRenderTarget(SceGxmRenderTarget *rt);
int sceGxmSyncObjectCreate(SceGxmSyncObject **s);
int sceGxmSyncObjectDestroy(SceGxmSyncObject *s);
int sceGxmDisplayQueueAddEntry(SceGxmSyncObject *old, SceGxmSyncObject *now, const void *data);
int sceGxmDisplayQueueFinish(void);
int sceGxmPadHeartbeat(const SceGxmColorSurface *s, SceGxmSyncObject *o);

int sceGxmColorSurfaceInit(SceGxmColorSurface *s, SceGxmColorFormat f, SceGxmColorSurfaceType t, SceGxmColorSurfaceScaleMode m,
                           SceGxmOutputRegisterSize r, unsigned int w, unsigned int h, unsigned int stride, void *data);
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface *s, SceGxmDepthStencilFormat f, SceGxmDepthStencilSurfaceType t,
                                  unsigned int stride, void *depth, void *stencil);
void sceGxmDepthStencilSurfaceSetBackgroundDepth(SceGxmDepthStencilSurface *s, float d);
void sceGxmDepthStencilSurfaceSetBackgroundStencil(SceGxmDepthStencilSurface *s, unsigned char v);
void sceGxmDepthStencilSurfaceSetForceLoadMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceLoadMode m);
void sceGxmDepthStencilSurfaceSetForceStoreMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceStoreMode m);

int sceGxmBeginScene(SceGxmContext *ctx, unsigned int flags, const SceGxmRenderTarget *rt, const void *valid,
                     SceGxmSyncObject *vs, SceGxmSyncObject *fs, const SceGxmColorSurface *c, const SceGxmDepthStencilSurface *d);
int sceGxmEndScene(SceGxmContext *ctx, const SceGxmNotification *v, const SceGxmNotification *f);
void sceGxmSetVertexProgram(SceGxmContext *ctx, const SceGxmVertexProgram *p);
void sceGxmSetFragmentProgram(SceGxmContext *ctx, const SceGxmFragmentProgram *p);
int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext *ctx, void **p);
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext *ctx, void **p);
int sceGxmSetVertexStream(SceGxmContext *ctx, unsigned int i, const void *p);
int sceGxmSetVertexUniformBuffer(SceGxmContext *ctx, unsigned int i, const void *p);
int sceGxmSetFragmentUniformBuffer(SceGxmContext *ctx, unsigned int i, const void *p);
int sceGxmSetVertexTexture(SceGxmContext *ctx, unsigned int i, const SceGxmTexture *t);
int sceGxmSetFragmentTexture(SceGxmContext *ctx, unsigned int i, const SceGxmTexture *t);
int sceGxmDraw(SceGxmContext *ctx, SceGxmPrimitiveType t, SceGxmIndexFormat f, const void *indices, unsigned int n);
int sceGxmDrawInstanced(SceGxmContext *ctx, SceGxmPrimitiveType t, SceGxmIndexFormat f, const void *indices, unsigned int n, unsigned int wrap);
void sceGxmSetViewport(SceGxmContext *ctx, float ox, float sx, float oy, float sy, float oz, float sz);
void sceGxmSetRegionClip(SceGxmContext *ctx, SceGxmRegionClipMode m, unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1);
void sceGxmSetCullMode(SceGxmContext *ctx, SceGxmCullMode m);
void sceGxmSetTwoSidedEnable(SceGxmContext *ctx, SceGxmTwoSidedMode m);
void sceGxmSetFrontDepthFunc(SceGxmContext *ctx, SceGxmDepthFunc f);
void sceGxmSetBackDepthFunc(SceGxmContext *ctx, SceGxmDepthFunc f);
void sceGxmSetFrontDepthWriteEnable(SceGxmContext *ctx, SceGxmDepthWriteMode m);
void sceGxmSetBackDepthWriteEnable(SceGxmContext *ctx, SceGxmDepthWriteMode m);
void sceGxmSetFrontDepthBias(SceGxmContext *ctx, int factor, int units);
void sceGxmSetFrontFragmentProgramEnable(SceGxmContext *ctx, SceGxmFragmentProgramMode m);
void sceGxmSetBackFragmentProgramEnable(SceGxmContext *ctx, SceGxmFragmentProgramMode m);
void sceGxmSetFrontStencilFunc(SceGxmContext *ctx, SceGxmStencilFunc f, SceGxmStencilOp fail, SceGxmStencilOp zfail, SceGxmStencilOp pass, unsigned char rmask, unsigned char wmask);
void sceGxmSetBackStencilFunc(SceGxmContext *ctx, SceGxmStencilFunc f, SceGxmStencilOp fail, SceGxmStencilOp zfail, SceGxmStencilOp pass, unsigned char rmask, unsigned char wmask);
void sceGxmSetFrontStencilRef(SceGxmContext *ctx, unsigned int r);
void sceGxmSetBackStencilRef(SceGxmContext *ctx, unsigned int r);

int sceGxmTextureInitLinear(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips);
int sceGxmTextureInitTiled(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips);
int sceGxmTextureInitSwizzled(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips);
int sceGxmTextureInitCube(SceGxmTexture *t, const void *data, SceGxmTextureFormat f, unsigned int w, unsigned int h, unsigned int mips);
int sceGxmTextureSetMinFilter(SceGxmTexture *t, SceGxmTextureFilter f);
int sceGxmTextureSetMagFilter(SceGxmTexture *t, SceGxmTextureFilter f);
int sceGxmTextureSetMipFilter(SceGxmTexture *t, SceGxmTextureMipFilter f);
int sceGxmTextureSetMipmapCount(SceGxmTexture *t, unsigned int n);
int sceGxmTextureSetUAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m);
int sceGxmTextureSetVAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m);
int sceGxmTextureSetLodBias(SceGxmTexture *t, unsigned int b);
unsigned int sceGxmTextureGetLodBias(const SceGxmTexture *t);

int sceGxmTransferCopy(uint32_t w, uint32_t h, uint32_t key, uint32_t keyMask, SceGxmTransferColorKeyMode km,
                       SceGxmTransferFormat sf, SceGxmTransferType st, const void *s, uint32_t sx, uint32_t sy, int32_t ss,
                       SceGxmTransferFormat df, SceGxmTransferType dt, void *d, uint32_t dx, uint32_t dy, int32_t ds,
                       SceGxmSyncObject *o, uint32_t flags, const SceGxmNotification *n);
int sceGxmTransferDownscale(SceGxmTransferFormat sf, const void *s, unsigned int sx, unsigned int sy, unsigned int sw, unsigned int sh,
                            int ss, SceGxmTransferFormat df, void *d, unsigned int dx, unsigned int dy, int ds,
                            SceGxmSyncObject *o, unsigned int flags, const SceGxmNotification *n);
int sceGxmTransferFinish(void);

int sceGxmShaderPatcherCreate(const SceGxmShaderPatcherParams *p, SceGxmShaderPatcher **out);
int sceGxmShaderPatcherDestroy(SceGxmShaderPatcher *sp);
int sceGxmShaderPatcherRegisterProgram(SceGxmShaderPatcher *sp, const SceGxmProgram *p, SceGxmShaderPatcherId *id);
int sceGxmShaderPatcherUnregisterProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id);
int sceGxmShaderPatcherCreateVertexProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, const SceGxmVertexAttribute *a, unsigned int na,
                                           const SceGxmVertexStream *s, unsigned int ns, SceGxmVertexProgram **out);
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, SceGxmOutputRegisterFormat f, SceGxmMultisampleMode m,
                                             const SceGxmBlendInfo *b, const SceGxmProgram *vp, SceGxmFragmentProgram **out);
int sceGxmShaderPatcherReleaseVertexProgram(SceGxmShaderPatcher *sp, SceGxmVertexProgram *p);
int sceGxmShaderPatcherReleaseFragmentProgram(SceGxmShaderPatcher *sp, SceGxmFragmentProgram *p);
unsigned int sceGxmShaderPatcherGetVertexUsseMemAllocated(const SceGxmShaderPatcher *sp);
unsigned int sceGxmShaderPatcherGetFragmentUsseMemAllocated(const SceGxmShaderPatcher *sp);

int sceGxmProgramCheck(const SceGxmProgram *p);
unsigned int sceGxmProgramGetSize(const SceGxmProgram *p);
SceGxmProgramType sceGxmProgramGetType(const SceGxmProgram *p);
SceBool sceGxmProgramIsDiscardUsed(const SceGxmProgram *p);
unsigned int sceGxmProgramGetDefaultUniformBufferSize(const SceGxmProgram *p);
unsigned int sceGxmProgramGetParameterCount(const SceGxmProgram *p);
const SceGxmProgramParameter *sceGxmProgramGetParameter(const SceGxmProgram *p, unsigned int i);
const SceGxmProgramParameter *sceGxmProgramFindParameterByName(const SceGxmProgram *p, const char *name);
SceGxmParameterCategory sceGxmProgramParameterGetCategory(const SceGxmProgramParameter *q);
const char *sceGxmProgramParameterGetName(const SceGxmProgramParameter *q);
SceGxmParameterType sceGxmProgramParameterGetType(const SceGxmProgramParameter *q);
unsigned int sceGxmProgramParameterGetComponentCount(const SceGxmProgramParameter *q);
unsigned int sceGxmProgramParameterGetArraySize(const SceGxmProgramParameter *q);
unsigned int sceGxmProgramParameterGetResourceIndex(const SceGxmProgramParameter *q);
unsigned int sceGxmProgramParameterGetContainerIndex(const SceGxmProgramParameter *q);
SceBool sceGxmProgramParameterIsSamplerCube(const SceGxmProgramParameter *q);
int sceGxmSetUniformDataF(void *buffer, const SceGxmProgramParameter *q, unsigned int at, unsigned int n, const float *v);
#endif
