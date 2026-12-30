// As funções do IDirect3DDevice9Ex, na ordem da tabela, como a Microsoft declara em d3d9.h.
// As 119 primeiras são as do IDirect3DDevice9, que é o que o GTA IV usa.
#pragma once

namespace arc {

constexpr int kFuncoesDoDevice = 134;
constexpr int kFuncoesDoDevice9 = 119;  // sem as do Ex

constexpr const char* kNomesDoDevice[kFuncoesDoDevice] = {
    "QueryInterface", "AddRef", "Release", "TestCooperativeLevel", "GetAvailableTextureMem",
    "EvictManagedResources", "GetDirect3D", "GetDeviceCaps", "GetDisplayMode", "GetCreationParameters",
    "SetCursorProperties", "SetCursorPosition", "ShowCursor", "CreateAdditionalSwapChain", "GetSwapChain",
    "GetNumberOfSwapChains", "Reset", "Present", "GetBackBuffer", "GetRasterStatus", "SetDialogBoxMode",
    "SetGammaRamp", "GetGammaRamp", "CreateTexture", "CreateVolumeTexture", "CreateCubeTexture",
    "CreateVertexBuffer", "CreateIndexBuffer", "CreateRenderTarget", "CreateDepthStencilSurface",
    "UpdateSurface", "UpdateTexture", "GetRenderTargetData", "GetFrontBufferData", "StretchRect", "ColorFill",
    "CreateOffscreenPlainSurface", "SetRenderTarget", "GetRenderTarget", "SetDepthStencilSurface",
    "GetDepthStencilSurface", "BeginScene", "EndScene", "Clear", "SetTransform", "GetTransform",
    "MultiplyTransform", "SetViewport", "GetViewport", "SetMaterial", "GetMaterial", "SetLight", "GetLight",
    "LightEnable", "GetLightEnable", "SetClipPlane", "GetClipPlane", "SetRenderState", "GetRenderState",
    "CreateStateBlock", "BeginStateBlock", "EndStateBlock", "SetClipStatus", "GetClipStatus", "GetTexture",
    "SetTexture", "GetTextureStageState", "SetTextureStageState", "GetSamplerState", "SetSamplerState",
    "ValidateDevice", "SetPaletteEntries", "GetPaletteEntries", "SetCurrentTexturePalette",
    "GetCurrentTexturePalette", "SetScissorRect", "GetScissorRect", "SetSoftwareVertexProcessing",
    "GetSoftwareVertexProcessing", "SetNPatchMode", "GetNPatchMode", "DrawPrimitive", "DrawIndexedPrimitive",
    "DrawPrimitiveUP", "DrawIndexedPrimitiveUP", "ProcessVertices", "CreateVertexDeclaration",
    "SetVertexDeclaration", "GetVertexDeclaration", "SetFVF", "GetFVF", "CreateVertexShader",
    "SetVertexShader", "GetVertexShader", "SetVertexShaderConstantF", "GetVertexShaderConstantF",
    "SetVertexShaderConstantI", "GetVertexShaderConstantI", "SetVertexShaderConstantB",
    "GetVertexShaderConstantB", "SetStreamSource", "GetStreamSource", "SetStreamSourceFreq",
    "GetStreamSourceFreq", "SetIndices", "GetIndices", "CreatePixelShader", "SetPixelShader",
    "GetPixelShader", "SetPixelShaderConstantF", "GetPixelShaderConstantF", "SetPixelShaderConstantI",
    "GetPixelShaderConstantI", "SetPixelShaderConstantB", "GetPixelShaderConstantB", "DrawRectPatch",
    "DrawTriPatch", "DeletePatch", "CreateQuery", "SetConvolutionMonoKernel", "ComposeRects", "PresentEx",
    "GetGPUThreadPriority", "SetGPUThreadPriority", "WaitForVBlank", "CheckResourceResidency",
    "SetMaximumFrameLatency", "GetMaximumFrameLatency", "CheckDeviceState", "CreateRenderTargetEx",
    "CreateOffscreenPlainSurfaceEx", "CreateDepthStencilSurfaceEx", "ResetEx", "GetDisplayModeEx",
};

constexpr bool mesmo_nome(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

// A posição de uma função na tabela, pelo nome. Assim nenhum número é escrito à mão.
constexpr int posicao_de(const char* nome) {
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        if (mesmo_nome(kNomesDoDevice[i], nome)) return i;
    }
    return -1;
}

// A posição já pronta no programa compilado. Chamar posicao_de no meio de uma função não garante isso: o Visual Studio
// procurava o nome de novo a cada pedido do jogo, e o motor próprio gastava cinco vezes mais (1.8.0).
template <int Posicao>
struct PosicaoFixa {
    static_assert(Posicao >= 0, "essa funcao nao existe no d3d9.h");
    static constexpr int valor = Posicao;
};
#define ARC_POSICAO(nome) (::arc::PosicaoFixa<::arc::posicao_de(#nome)>::valor)

}  // namespace arc
