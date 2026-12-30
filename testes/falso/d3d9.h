// Direct3D 9 de mentira, para testar no Linux. Só a assinatura das funções; quem faz de conta é o
// placa_falsa.h. As que a camada não usa chamam-se "vago_" e derrubam o teste se alguém chamar.
#pragma once
#include <windows.h>
// Gerado a partir da ordem oficial da tabela de funcoes (metadados da Microsoft no crate windows 0.58).
struct IDirect3DDevice9;
struct IDirect3DDevice9Ex;
struct IDirect3DSurface9;
struct IDirect3DSwapChain9;
struct IDirect3DStateBlock9;
struct D3DDISPLAYMODEEX;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
struct IDirect3DBaseTexture9;
struct IDirect3DVertexBuffer9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DIndexBuffer9;
struct IDirect3DVolumeTexture9;
enum D3DBACKBUFFER_TYPE : unsigned { D3DBACKBUFFER_TYPE_ZERO = 0 };
enum D3DDEVTYPE : unsigned { D3DDEVTYPE_ZERO, D3DDEVTYPE_HAL };
enum D3DPRIMITIVETYPE : unsigned { D3DPRIMITIVETYPE_ZERO = 0 };
enum D3DRENDERSTATETYPE : unsigned { D3DRENDERSTATETYPE_ZERO = 0 };
enum D3DSTATEBLOCKTYPE : unsigned { D3DSTATEBLOCKTYPE_ZERO = 0 };
enum D3DTEXTURESTAGESTATETYPE : unsigned { D3DTEXTURESTAGESTATETYPE_ZERO = 0 };
typedef unsigned int D3DCOLOR;
#define D3D_OK ((HRESULT)0)
#define D3DERR_WASSTILLDRAWING ((HRESULT)0x8876021Cu)
#define D3DERR_DRIVERINTERNALERROR ((HRESULT)0x88760827u)
#define D3DERR_NOTAVAILABLE ((HRESULT)0x8876086Au)
#define D3DERR_INVALIDCALL ((HRESULT)0x8876086Cu)
#define D3DERR_DEVICELOST ((HRESULT)0x88760868u)
constexpr D3DBACKBUFFER_TYPE D3DBACKBUFFER_TYPE_MONO = (D3DBACKBUFFER_TYPE)0u;
constexpr DWORD D3DCULL_NONE = 1u;
constexpr DWORD D3DFILL_SOLID = 3u;
constexpr DWORD D3DPRESENT_INTERVAL_IMMEDIATE = 0x80000000u;
constexpr D3DPRIMITIVETYPE D3DPT_TRIANGLELIST = (D3DPRIMITIVETYPE)4u;
constexpr D3DRENDERSTATETYPE D3DRS_ALPHABLENDENABLE = (D3DRENDERSTATETYPE)27u;
constexpr D3DRENDERSTATETYPE D3DRS_ALPHATESTENABLE = (D3DRENDERSTATETYPE)15u;
constexpr D3DRENDERSTATETYPE D3DRS_CLIPPLANEENABLE = (D3DRENDERSTATETYPE)152u;
constexpr D3DRENDERSTATETYPE D3DRS_COLORWRITEENABLE = (D3DRENDERSTATETYPE)168u;
constexpr D3DRENDERSTATETYPE D3DRS_CULLMODE = (D3DRENDERSTATETYPE)22u;
constexpr D3DRENDERSTATETYPE D3DRS_FILLMODE = (D3DRENDERSTATETYPE)8u;
constexpr D3DRENDERSTATETYPE D3DRS_FOGENABLE = (D3DRENDERSTATETYPE)28u;
constexpr D3DRENDERSTATETYPE D3DRS_SCISSORTESTENABLE = (D3DRENDERSTATETYPE)174u;
constexpr D3DRENDERSTATETYPE D3DRS_SRGBWRITEENABLE = (D3DRENDERSTATETYPE)194u;
constexpr D3DRENDERSTATETYPE D3DRS_STENCILENABLE = (D3DRENDERSTATETYPE)52u;
constexpr D3DRENDERSTATETYPE D3DRS_ZENABLE = (D3DRENDERSTATETYPE)7u;
constexpr D3DRENDERSTATETYPE D3DRS_ZWRITEENABLE = (D3DRENDERSTATETYPE)14u;
constexpr DWORD D3DZB_FALSE = 0u;
enum D3DFORMAT : unsigned { D3DFMT_UNKNOWN = 0, D3DFMT_A8R8G8B8 = 21, D3DFMT_X8R8G8B8 = 22, D3DFMT_A2R10G10B10 = 35, D3DFMT_A16B16G16R16F = 113, D3DFMT_INDEX16 = 101, D3DFMT_INDEX32 = 102, D3DFMT_R32F = 114, D3DFMT_DXT1 = 0x31545844 }; enum D3DMULTISAMPLE_TYPE : unsigned { D3DMULTISAMPLE_NONE = 0 }; enum D3DTEXTUREFILTERTYPE : unsigned { D3DTEXF_NONE = 0, D3DTEXF_POINT = 1, D3DTEXF_LINEAR = 2 };
#define D3DLOCK_READONLY 0x10L
enum D3DPOOL : unsigned { D3DPOOL_DEFAULT = 0, D3DPOOL_SYSTEMMEM = 2 };
struct D3DLOCKED_RECT { int Pitch; void* pBits; }; struct D3DVIEWPORT9 { DWORD X, Y, Width, Height; float MinZ, MaxZ; };
struct D3DSURFACE_DESC { D3DFORMAT Format; int Type; DWORD Usage; D3DPOOL Pool; int MultiSampleType; DWORD MultiSampleQuality; UINT Width, Height; };
enum D3DRESOURCETYPE : unsigned { D3DRTYPE_SURFACE = 1, D3DRTYPE_TEXTURE = 3, D3DRTYPE_VOLUMETEXTURE = 4, D3DRTYPE_CUBETEXTURE = 5 };
enum D3DCUBEMAP_FACES : unsigned { D3DCUBEMAP_FACE_POSITIVE_X = 0 };
struct D3DVOLUME_DESC { D3DFORMAT Format; D3DRESOURCETYPE Type; DWORD Usage; D3DPOOL Pool; UINT Width, Height, Depth; };
struct D3DLOCKED_BOX { int RowPitch, SlicePitch; void* pBits; };
struct D3DVERTEXBUFFER_DESC { D3DFORMAT Format; D3DRESOURCETYPE Type; DWORD Usage; D3DPOOL Pool; UINT Size; DWORD FVF; };
struct D3DINDEXBUFFER_DESC { D3DFORMAT Format; D3DRESOURCETYPE Type; DWORD Usage; D3DPOOL Pool; UINT Size; };
struct D3DMATERIAL9 { float v[17]; };
struct D3DDISPLAYMODE { UINT Width, Height, RefreshRate; D3DFORMAT Format; };
#define D3DPRESENTFLAG_LOCKABLE_BACKBUFFER 1ul
struct D3DPRESENT_PARAMETERS { UINT BackBufferWidth, BackBufferHeight; int BackBufferFormat; UINT BackBufferCount; int MultiSampleType; DWORD MultiSampleQuality; int SwapEffect; HWND hDeviceWindow; BOOL Windowed, EnableAutoDepthStencil; int AutoDepthStencilFormat; DWORD Flags; UINT FullScreen_RefreshRateInHz, PresentationInterval; };
// ---- usados pelos efeitos
enum D3DSAMPLERSTATETYPE : unsigned { D3DSAMP_ADDRESSU = 1, D3DSAMP_ADDRESSV = 2, D3DSAMP_MAGFILTER = 5, D3DSAMP_MINFILTER = 6, D3DSAMP_MIPFILTER = 7, D3DSAMP_SRGBTEXTURE = 11 };
enum D3DQUERYTYPE : unsigned { D3DQUERYTYPE_OCCLUSION = 9, D3DQUERYTYPE_TIMESTAMP = 10, D3DQUERYTYPE_TIMESTAMPDISJOINT = 11, D3DQUERYTYPE_TIMESTAMPFREQ = 12 };
enum { D3DTADDRESS_CLAMP = 3, D3DUSAGE_RENDERTARGET = 1, D3DUSAGE_DYNAMIC = 0x200, D3DISSUE_END = 1, D3DISSUE_BEGIN = 2 };
enum { D3DDECLTYPE_FLOAT4 = 3, D3DDECLTYPE_UNUSED = 17, D3DDECLMETHOD_DEFAULT = 0, D3DDECLUSAGE_POSITION = 0, D3DDECLUSAGE_TEXCOORD = 5 };
struct D3DVERTEXELEMENT9 { WORD Stream, Offset; BYTE Type, Method, Usage, UsageIndex; };
#define D3DDECL_END() {0xFF, 0, D3DDECLTYPE_UNUSED, 0, 0, 0}
struct IUnknown { virtual HRESULT QueryInterface(REFIID, void**) = 0; virtual unsigned long AddRef() = 0; virtual unsigned long Release() = 0; };
// Daqui em diante, o que só a gravação de um quadro usa responde "não dá" se o teste não disser outra coisa.
#define NAO_DA { return D3DERR_NOTAVAILABLE; }
struct IDirect3DVertexShader9 : IUnknown { virtual HRESULT GetFunction(void*,UINT*) NAO_DA };
struct IDirect3DPixelShader9 : IUnknown { virtual HRESULT GetFunction(void*,UINT*) NAO_DA };
struct IDirect3DBaseTexture9 : IUnknown {
    virtual D3DRESOURCETYPE GetType() { return D3DRTYPE_TEXTURE; }
    virtual DWORD GetLevelCount() { return 1; }
};
struct IDirect3DIndexBuffer9 : IUnknown {
    virtual HRESULT GetDesc(D3DINDEXBUFFER_DESC*) NAO_DA
    virtual HRESULT Lock(UINT,UINT,void**,DWORD) NAO_DA
    virtual HRESULT Unlock() NAO_DA
};
struct IDirect3DCubeTexture9 : IDirect3DBaseTexture9 {
    virtual HRESULT GetLevelDesc(UINT,D3DSURFACE_DESC*) NAO_DA
    virtual HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES,UINT,IDirect3DSurface9**) NAO_DA
};
struct IDirect3DVolumeTexture9 : IDirect3DBaseTexture9 {
    virtual HRESULT GetLevelDesc(UINT,D3DVOLUME_DESC*) NAO_DA
    virtual HRESULT LockBox(UINT,D3DLOCKED_BOX*,const void*,DWORD) NAO_DA
    virtual HRESULT UnlockBox(UINT) NAO_DA
};
enum D3DTRANSFORMSTATETYPE : unsigned { D3DTS_VIEW = 2 };
struct D3DMATRIX { float m[4][4]; };
struct D3DADAPTER_IDENTIFIER9 { char Description[512]; };
enum { D3DSWAPEFFECT_DISCARD = 1, D3D_SDK_VERSION = 32, D3DCREATE_FPU_PRESERVE = 2, D3DCREATE_MULTITHREADED = 4, D3DCREATE_HARDWARE_VERTEXPROCESSING = 0x40 };
struct D3DRECT { LONG x1, y1, x2, y2; };
struct IDirect3DTexture9 : IDirect3DBaseTexture9 {
    virtual HRESULT GetSurfaceLevel(UINT,IDirect3DSurface9**) = 0;
    virtual HRESULT GetLevelDesc(UINT,D3DSURFACE_DESC*) NAO_DA
    virtual HRESULT LockRect(UINT,D3DLOCKED_RECT*,const RECT*,DWORD) NAO_DA
    virtual HRESULT UnlockRect(UINT) NAO_DA
};
struct IDirect3DQuery9 : IUnknown {
    virtual HRESULT Issue(DWORD) = 0;
    virtual HRESULT GetData(void*,DWORD,DWORD) = 0;
};
struct IDirect3DVertexBuffer9 : IUnknown {
    virtual HRESULT GetDesc(D3DVERTEXBUFFER_DESC*) NAO_DA
    virtual HRESULT Lock(UINT,UINT,void**,DWORD) NAO_DA
    virtual HRESULT Unlock() NAO_DA
};
struct IDirect3DVertexDeclaration9 : IUnknown { virtual HRESULT GetDeclaration(D3DVERTEXELEMENT9*,UINT*) NAO_DA };
struct IDirect3D9 : IUnknown {
    virtual void vago_RegisterSoftwareDevice() { __builtin_trap(); }
    virtual void vago_GetAdapterCount() { __builtin_trap(); }
    virtual HRESULT GetAdapterIdentifier(UINT,DWORD,D3DADAPTER_IDENTIFIER9*) NAO_DA
    virtual UINT GetAdapterModeCount(UINT,D3DFORMAT) { return 7; }
    virtual HRESULT EnumAdapterModes(UINT,D3DFORMAT,UINT,D3DDISPLAYMODE*) NAO_DA
    virtual HRESULT GetAdapterDisplayMode(UINT,D3DDISPLAYMODE*) = 0;
    virtual void vago_CheckDeviceType() { __builtin_trap(); }
    virtual void vago_CheckDeviceFormat() { __builtin_trap(); }
    virtual void vago_CheckDeviceMultiSampleType() { __builtin_trap(); }
    virtual void vago_CheckDepthStencilMatch() { __builtin_trap(); }
    virtual void vago_CheckDeviceFormatConversion() { __builtin_trap(); }
    virtual void vago_GetDeviceCaps() { __builtin_trap(); }
    virtual void vago_GetAdapterMonitor() { __builtin_trap(); }
    virtual HRESULT CreateDevice(UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,IDirect3DDevice9**) = 0;
};
struct IDirect3D9Ex : IDirect3D9 {
    virtual void vago_GetAdapterModeCountEx() { __builtin_trap(); }
    virtual void vago_EnumAdapterModesEx() { __builtin_trap(); }
    virtual void vago_GetAdapterDisplayModeEx() { __builtin_trap(); }
    virtual HRESULT CreateDeviceEx(UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,D3DDISPLAYMODEEX*,IDirect3DDevice9Ex**) = 0;
    virtual void vago_GetAdapterLUID() { __builtin_trap(); }
};
struct IDirect3DSurface9 : IUnknown {
    virtual void vago_GetDevice() { __builtin_trap(); }
    virtual void vago_SetPrivateData() { __builtin_trap(); }
    virtual void vago_GetPrivateData() { __builtin_trap(); }
    virtual void vago_FreePrivateData() { __builtin_trap(); }
    virtual void vago_SetPriority() { __builtin_trap(); }
    virtual void vago_GetPriority() { __builtin_trap(); }
    virtual void vago_PreLoad() { __builtin_trap(); }
    virtual void vago_GetType() { __builtin_trap(); }
    virtual HRESULT GetContainer(REFIID,void**) NAO_DA
    virtual HRESULT GetDesc(D3DSURFACE_DESC*) = 0;
    virtual HRESULT LockRect(D3DLOCKED_RECT*,const RECT*,DWORD) = 0;
    virtual HRESULT UnlockRect() = 0;
    virtual void vago_GetDC() { __builtin_trap(); }
    virtual void vago_ReleaseDC() { __builtin_trap(); }
};
struct IDirect3DStateBlock9 : IUnknown {
    virtual void vago_GetDevice() { __builtin_trap(); }
    virtual HRESULT Capture() = 0;
    virtual HRESULT Apply() = 0;
};
struct IDirect3DSwapChain9 : IUnknown {
    virtual HRESULT Present(const RECT*,const RECT*,HWND,const RGNDATA*,DWORD) = 0;
    virtual void vago_GetFrontBufferData() { __builtin_trap(); }
    virtual HRESULT GetBackBuffer(UINT,D3DBACKBUFFER_TYPE,IDirect3DSurface9**) = 0;
    virtual void vago_GetRasterStatus() { __builtin_trap(); }
    virtual HRESULT GetDisplayMode(D3DDISPLAYMODE*) = 0;
    virtual HRESULT GetDevice(IDirect3DDevice9**) = 0;
    virtual HRESULT GetPresentParameters(D3DPRESENT_PARAMETERS*) = 0;
};
struct IDirect3DDevice9 : IUnknown {
    virtual HRESULT TestCooperativeLevel() = 0;
    virtual void vago_GetAvailableTextureMem() { __builtin_trap(); }
    virtual void vago_EvictManagedResources() { __builtin_trap(); }
    virtual void vago_GetDirect3D() { __builtin_trap(); }
    virtual void vago_GetDeviceCaps() { __builtin_trap(); }
    virtual HRESULT GetDisplayMode(UINT,D3DDISPLAYMODE*) = 0;
    virtual void vago_GetCreationParameters() { __builtin_trap(); }
    virtual void vago_SetCursorProperties() { __builtin_trap(); }
    virtual void vago_SetCursorPosition() { __builtin_trap(); }
    virtual void vago_ShowCursor() { __builtin_trap(); }
    virtual void vago_CreateAdditionalSwapChain() { __builtin_trap(); }
    virtual HRESULT GetSwapChain(UINT,IDirect3DSwapChain9**) = 0;
    virtual void vago_GetNumberOfSwapChains() { __builtin_trap(); }
    virtual HRESULT Reset(D3DPRESENT_PARAMETERS*) = 0;
    virtual HRESULT Present(const RECT*,const RECT*,HWND,const RGNDATA*) = 0;
    virtual HRESULT GetBackBuffer(UINT,UINT,D3DBACKBUFFER_TYPE,IDirect3DSurface9**) = 0;
    virtual void vago_GetRasterStatus() { __builtin_trap(); }
    virtual void vago_SetDialogBoxMode() { __builtin_trap(); }
    virtual void vago_SetGammaRamp() { __builtin_trap(); }
    virtual void vago_GetGammaRamp() { __builtin_trap(); }
    virtual HRESULT CreateTexture(UINT,UINT,UINT,DWORD,D3DFORMAT,D3DPOOL,IDirect3DTexture9**,HANDLE*) = 0;
    virtual void vago_CreateVolumeTexture() { __builtin_trap(); }
    virtual HRESULT CreateCubeTexture(UINT,UINT,DWORD,D3DFORMAT,D3DPOOL,IDirect3DCubeTexture9**,HANDLE*) = 0;
    virtual HRESULT CreateVertexBuffer(UINT,DWORD,DWORD,D3DPOOL,IDirect3DVertexBuffer9**,HANDLE*) = 0;
    virtual HRESULT CreateIndexBuffer(UINT,DWORD,D3DFORMAT,D3DPOOL,IDirect3DIndexBuffer9**,HANDLE*) = 0;
    virtual HRESULT CreateRenderTarget(UINT,UINT,D3DFORMAT,D3DMULTISAMPLE_TYPE,DWORD,BOOL,IDirect3DSurface9**,HANDLE*) NAO_DA
    virtual void vago_CreateDepthStencilSurface() { __builtin_trap(); }
    virtual HRESULT UpdateSurface(IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const POINT*) = 0;
    virtual HRESULT UpdateTexture(IDirect3DBaseTexture9*,IDirect3DBaseTexture9*) = 0;
    virtual HRESULT GetRenderTargetData(IDirect3DSurface9*,IDirect3DSurface9*) NAO_DA
    virtual void vago_GetFrontBufferData() { __builtin_trap(); }
    virtual HRESULT StretchRect(IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const RECT*,D3DTEXTUREFILTERTYPE) = 0;
    virtual HRESULT ColorFill(IDirect3DSurface9*,const RECT*,D3DCOLOR) NAO_DA
    virtual HRESULT CreateOffscreenPlainSurface(UINT,UINT,D3DFORMAT,D3DPOOL,IDirect3DSurface9**,HANDLE*) = 0;
    virtual HRESULT SetRenderTarget(DWORD,IDirect3DSurface9*) = 0;
    virtual HRESULT GetRenderTarget(DWORD,IDirect3DSurface9**) = 0;
    virtual HRESULT SetDepthStencilSurface(IDirect3DSurface9*) = 0;
    virtual HRESULT GetDepthStencilSurface(IDirect3DSurface9**) = 0;
    virtual HRESULT BeginScene() = 0;
    virtual HRESULT EndScene() = 0;
    virtual HRESULT Clear(DWORD,const D3DRECT*,DWORD,D3DCOLOR,float,DWORD) = 0;
    virtual HRESULT SetTransform(D3DTRANSFORMSTATETYPE,const D3DMATRIX*) = 0;
    virtual HRESULT GetTransform(D3DTRANSFORMSTATETYPE,D3DMATRIX*) NAO_DA
    virtual void vago_MultiplyTransform() { __builtin_trap(); }
    virtual HRESULT SetViewport(const D3DVIEWPORT9*) = 0;
    virtual HRESULT GetViewport(D3DVIEWPORT9*) = 0;
    virtual HRESULT SetMaterial(const D3DMATERIAL9*) NAO_DA
    virtual HRESULT GetMaterial(D3DMATERIAL9*) NAO_DA
    virtual void vago_SetLight() { __builtin_trap(); }
    virtual void vago_GetLight() { __builtin_trap(); }
    virtual void vago_LightEnable() { __builtin_trap(); }
    virtual void vago_GetLightEnable() { __builtin_trap(); }
    virtual HRESULT SetClipPlane(DWORD,const float*) NAO_DA
    virtual HRESULT GetClipPlane(DWORD,float*) NAO_DA
    virtual HRESULT SetRenderState(D3DRENDERSTATETYPE,DWORD) = 0;
    virtual HRESULT GetRenderState(D3DRENDERSTATETYPE,DWORD*) = 0;
    virtual void vago_CreateStateBlock() { __builtin_trap(); }
    virtual HRESULT BeginStateBlock() NAO_DA
    virtual void vago_EndStateBlock() { __builtin_trap(); }
    virtual void vago_SetClipStatus() { __builtin_trap(); }
    virtual void vago_GetClipStatus() { __builtin_trap(); }
    virtual HRESULT GetTexture(DWORD,IDirect3DBaseTexture9**) = 0;
    virtual HRESULT SetTexture(DWORD,IDirect3DBaseTexture9*) = 0;
    virtual HRESULT GetTextureStageState(DWORD,D3DTEXTURESTAGESTATETYPE,DWORD*) NAO_DA
    virtual HRESULT SetTextureStageState(DWORD,D3DTEXTURESTAGESTATETYPE,DWORD) = 0;
    virtual HRESULT GetSamplerState(DWORD,D3DSAMPLERSTATETYPE,DWORD*) = 0;
    virtual HRESULT SetSamplerState(DWORD,D3DSAMPLERSTATETYPE,DWORD) = 0;
    virtual void vago_ValidateDevice() { __builtin_trap(); }
    virtual void vago_SetPaletteEntries() { __builtin_trap(); }
    virtual void vago_GetPaletteEntries() { __builtin_trap(); }
    virtual void vago_SetCurrentTexturePalette() { __builtin_trap(); }
    virtual void vago_GetCurrentTexturePalette() { __builtin_trap(); }
    virtual HRESULT SetScissorRect(const RECT*) = 0;
    virtual HRESULT GetScissorRect(RECT*) = 0;
    virtual void vago_SetSoftwareVertexProcessing() { __builtin_trap(); }
    virtual void vago_GetSoftwareVertexProcessing() { __builtin_trap(); }
    virtual void vago_SetNPatchMode() { __builtin_trap(); }
    virtual void vago_GetNPatchMode() { __builtin_trap(); }
    virtual HRESULT DrawPrimitive(D3DPRIMITIVETYPE,UINT,UINT) = 0;
    virtual HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT) = 0;
    virtual HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE,UINT,const void*,UINT) = 0;
    virtual HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT) = 0;
    virtual void vago_ProcessVertices() { __builtin_trap(); }
    virtual HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9*,IDirect3DVertexDeclaration9**) = 0;
    virtual HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9*) = 0;
    virtual HRESULT GetVertexDeclaration(IDirect3DVertexDeclaration9**) = 0;
    virtual HRESULT SetFVF(DWORD) = 0;
    virtual HRESULT GetFVF(DWORD*) = 0;
    virtual HRESULT CreateVertexShader(const DWORD*,IDirect3DVertexShader9**) = 0;
    virtual HRESULT SetVertexShader(IDirect3DVertexShader9*) = 0;
    virtual HRESULT GetVertexShader(IDirect3DVertexShader9**) = 0;
    virtual HRESULT SetVertexShaderConstantF(UINT,const float*,UINT) = 0;
    virtual HRESULT GetVertexShaderConstantF(UINT,float*,UINT) NAO_DA
    virtual HRESULT SetVertexShaderConstantI(UINT,const int*,UINT) = 0;
    virtual HRESULT GetVertexShaderConstantI(UINT,int*,UINT) NAO_DA
    virtual HRESULT SetVertexShaderConstantB(UINT,const BOOL*,UINT) = 0;
    virtual HRESULT GetVertexShaderConstantB(UINT,BOOL*,UINT) NAO_DA
    virtual HRESULT SetStreamSource(UINT,IDirect3DVertexBuffer9*,UINT,UINT) = 0;
    virtual HRESULT GetStreamSource(UINT,IDirect3DVertexBuffer9**,UINT*,UINT*) = 0;
    virtual HRESULT SetStreamSourceFreq(UINT,UINT) = 0;
    virtual HRESULT GetStreamSourceFreq(UINT,UINT*) = 0;
    virtual HRESULT SetIndices(IDirect3DIndexBuffer9*) = 0;
    virtual HRESULT GetIndices(IDirect3DIndexBuffer9**) NAO_DA
    virtual HRESULT CreatePixelShader(const DWORD*,IDirect3DPixelShader9**) = 0;
    virtual HRESULT SetPixelShader(IDirect3DPixelShader9*) = 0;
    virtual HRESULT GetPixelShader(IDirect3DPixelShader9**) = 0;
    virtual HRESULT SetPixelShaderConstantF(UINT,const float*,UINT) = 0;
    virtual HRESULT GetPixelShaderConstantF(UINT,float*,UINT) NAO_DA
    virtual HRESULT SetPixelShaderConstantI(UINT,const int*,UINT) = 0;
    virtual HRESULT GetPixelShaderConstantI(UINT,int*,UINT) NAO_DA
    virtual HRESULT SetPixelShaderConstantB(UINT,const BOOL*,UINT) = 0;
    virtual HRESULT GetPixelShaderConstantB(UINT,BOOL*,UINT) NAO_DA
    virtual void vago_DrawRectPatch() { __builtin_trap(); }
    virtual void vago_DrawTriPatch() { __builtin_trap(); }
    virtual void vago_DeletePatch() { __builtin_trap(); }
    virtual HRESULT CreateQuery(D3DQUERYTYPE,IDirect3DQuery9**) = 0;
};
struct IDirect3DDevice9Ex : IDirect3DDevice9 {
    virtual void vago_SetConvolutionMonoKernel() { __builtin_trap(); }
    virtual void vago_ComposeRects() { __builtin_trap(); }
    virtual HRESULT PresentEx(const RECT*,const RECT*,HWND,const RGNDATA*,DWORD) = 0;
    virtual void vago_GetGPUThreadPriority() { __builtin_trap(); }
    virtual void vago_SetGPUThreadPriority() { __builtin_trap(); }
    virtual void vago_WaitForVBlank() { __builtin_trap(); }
    virtual void vago_CheckResourceResidency() { __builtin_trap(); }
    virtual void vago_SetMaximumFrameLatency() { __builtin_trap(); }
    virtual void vago_GetMaximumFrameLatency() { __builtin_trap(); }
    virtual void vago_CheckDeviceState() { __builtin_trap(); }
    virtual void vago_CreateRenderTargetEx() { __builtin_trap(); }
    virtual void vago_CreateOffscreenPlainSurfaceEx() { __builtin_trap(); }
    virtual void vago_CreateDepthStencilSurfaceEx() { __builtin_trap(); }
    virtual void vago_ResetEx() { __builtin_trap(); }
    virtual void vago_GetDisplayModeEx() { __builtin_trap(); }
};
