#define COBJMACROS
#include <windows.h>

#include <d3dcompiler.h>
#include <stdio.h>

static const char source[] = "Texture2D picture : register(t0);\n"
                             "SamplerState smooth : register(s0);\n"
                             "struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };\n"
                             "Vertex vertex_main(float2 position : POSITION, float2 uv : TEXCOORD0) {\n"
                             "    Vertex v;\n"
                             "    v.position = float4(position, 0, 1);\n"
                             "    v.uv = uv;\n"
                             "    return v;\n"
                             "}\n"
                             "float4 pixel_main(Vertex v) : SV_Target { return picture.Sample(smooth, v.uv); }\n";

static int print_shader(pD3DCompile compile, const char *array, const char *entry, const char *target) {
    ID3DBlob *code = NULL, *errors = NULL;
    HRESULT result = compile(source, sizeof source - 1, "overlay", NULL, NULL, entry, target,
                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(result)) {
        const char *message = errors ? ID3D10Blob_GetBufferPointer(errors) : "";
        fprintf(stderr, "%s: %08lx %s\n", entry, result, message);
        return 0;
    }
    const unsigned char *bytes = ID3D10Blob_GetBufferPointer(code);
    unsigned size = (unsigned)ID3D10Blob_GetBufferSize(code);
    printf("static const unsigned char %s[%u] = {", array, size);
    for (unsigned i = 0; i < size; i++) printf("%s%u,", i % 32 ? "" : "\n  ", bytes[i]);
    printf("\n};\n");
    return 1;
}

int main(void) {
    HMODULE compiler = LoadLibraryA("d3dcompiler_47.dll");
    pD3DCompile compile = compiler ? (pD3DCompile)(void *)GetProcAddress(compiler, "D3DCompile") : NULL;
    if (!compile) return 1;
    return !(print_shader(compile, "VS", "vertex_main", "vs_4_0") &&
             print_shader(compile, "PS", "pixel_main", "ps_4_0"));
}
