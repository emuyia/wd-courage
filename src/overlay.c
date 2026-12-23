#include "common.h"
#include <initguid.h>

#include "overlay.h"
#include "config.h"
#include "input.h"
#include "memory.h"
#include "shaders.h"

static volatile int current_pointer;

static wchar_t subtitle[1024];
static volatile LONG subtitle_version;

void overlay_set_pointer(int pointer) { current_pointer = pointer; }

void overlay_set_subtitle(const wchar_t *text) {
    lock_state();
    wcsncpy(subtitle, text, ARRAY_SIZE(subtitle) - 1);
    subtitle_version++;
    unlock_state();
}

static wchar_t font_name[64] = L"Malgun Gothic";

#define MAX_FILE_SIZE (64 << 20)

static void *read_file_part(HANDLE file, uint64_t offset, uint64_t size) {
    if (size > MAX_FILE_SIZE) return NULL;
    void *data = malloc(size);
    LARGE_INTEGER position = {.QuadPart = (LONGLONG)offset};
    DWORD read;
    if (data && SetFilePointerEx(file, position, NULL, FILE_BEGIN) && ReadFile(file, data, (DWORD)size, &read, NULL) &&
        read == size)
        return data;
    free(data);
    return NULL;
}

static int load_font_at(HANDLE file, uint64_t offset, uint64_t size) {
    void *font = read_file_part(file, offset, size);
    DWORD count = 0;
    int ok = font && size > 4 && !memcmp(font, "OTTO", 4) && AddFontMemResourceEx(font, (DWORD)size, NULL, &count);
    free(font);
    return ok;
}

static int load_font_from_pak(const wchar_t *path) {
    static const char name[] = "NotoSansCJKkr-Medium.ufont";
    enum { FOOTER_SIZE = 44, MAGIC = 0x5A6F12E1, ENTRY_HEADER_SIZE = 53 };
    struct __attribute__((packed)) {
        uint32_t magic, version;
        uint64_t index_offset, index_size;
    } *footer;
    struct __attribute__((packed)) {
        uint64_t offset, size, uncompressed_size;
        uint32_t compression;
    } entry;

    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER file_size = {0};
    GetFileSizeEx(file, &file_size);

    int ok = 0;
    footer = read_file_part(file, file_size.QuadPart - FOOTER_SIZE, FOOTER_SIZE);
    uint64_t index_size = footer && footer->magic == MAGIC ? footer->index_size : 0;
    char *index = index_size ? read_file_part(file, footer->index_offset, index_size) : NULL;
    for (uint64_t i = 0; index && i + sizeof name + sizeof entry <= index_size; i++) {
        if (memcmp(index + i, name, sizeof name)) continue;
        memcpy(&entry, index + i + sizeof name, sizeof entry);
        if (!entry.compression) ok = load_font_at(file, entry.offset + ENTRY_HEADER_SIZE, entry.size);
        break;
    }
    free(index);
    free(footer);
    CloseHandle(file);
    return ok;
}

static void load_font(void) {
    wchar_t game_dir[MAX_PATH], path[MAX_PATH];
    GetModuleFileNameW(NULL, game_dir, MAX_PATH);
    for (int i = 0; i < 3; i++) {
        wchar_t *slash = wcsrchr(game_dir, L'\\');
        if (slash) *slash = 0;
    }

    WIN32_FIND_DATAW found;
    swprintf(path, MAX_PATH, L"%ls\\Content\\Paks\\*.pak", game_dir);
    HANDLE search = FindFirstFileW(path, &found);
    if (search != INVALID_HANDLE_VALUE) {
        int ok;
        do {
            swprintf(path, MAX_PATH, L"%ls\\Content\\Paks\\%ls", game_dir, found.cFileName);
            ok = load_font_from_pak(path);
        } while (!ok && FindNextFileW(search, &found));
        FindClose(search);
        if (ok) wcscpy(font_name, L"Noto Sans CJK KR Medium");
    }
    log_line("subtitle font: %ls", font_name);
}

typedef struct {
    ID3D11ShaderResourceView *view;
    int width, height;
} Picture;

static struct {
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    ID3D11VertexShader *vertex_shader;
    ID3D11PixelShader *pixel_shader;
    ID3D11InputLayout *input_layout;
    ID3D11Buffer *vertices;
    ID3D11SamplerState *sampler;
    ID3D11BlendState *blend;
    ID3D11RasterizerState *rasteriser;
    ID3D11DepthStencilState *depth;
    int ready;

    Picture dot, ring, arrow, subtitle;
    LONG shown_version;
    int shown_window_height;
} gfx;

static Picture make_picture(const uint32_t *pixels, int width, int height) {
    Picture picture = {0};
    D3D11_TEXTURE2D_DESC desc = {
        .Width = width,
        .Height = height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_IMMUTABLE,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
    };
    D3D11_SUBRESOURCE_DATA data = {.pSysMem = pixels, .SysMemPitch = width * 4};
    ID3D11Texture2D *texture;
    if (FAILED(ID3D11Device_CreateTexture2D(gfx.device, &desc, &data, &texture))) return picture;
    if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.device, (ID3D11Resource *)texture, NULL, &picture.view))) {
        picture.width = width;
        picture.height = height;
    }
    ID3D11Texture2D_Release(texture);
    return picture;
}

static void free_picture(Picture *picture) {
    if (picture->view) ID3D11ShaderResourceView_Release(picture->view);
    memset(picture, 0, sizeof *picture);
}

static uint32_t grey(float white, float alpha) {
    uint32_t c = (uint32_t)(clampf(white, 0, 1) * 255 + .5f), a = (uint32_t)(clampf(alpha, 0, 1) * 255 + .5f);
    return a << 24 | c << 16 | c << 8 | c;
}

enum { ICON_SIZE = 64 };

static Picture make_crosshair(int is_ring) {
    static uint32_t pixels[ICON_SIZE * ICON_SIZE];
    const float CENTRE = (ICON_SIZE - 1) / 2.f, RING_RADIUS = 22, DOT_RADIUS = 21;
    for (int y = 0; y < ICON_SIZE; y++)
        for (int x = 0; x < ICON_SIZE; x++) {
            float radius = sqrtf((x - CENTRE) * (x - CENTRE) + (y - CENTRE) * (y - CENTRE)), white, rim;
            if (is_ring) {
                float off = fabsf(radius - RING_RADIUS);
                white = clampf(5.5f - off, 0, 1);
                rim = clampf(8.5f - off, 0, 1);
            } else {
                white = clampf(DOT_RADIUS - radius, 0, 1);
                rim = clampf(DOT_RADIUS + 9 - radius, 0, 1);
            }
            pixels[y * ICON_SIZE + x] = grey(white * (is_ring ? 1.f : .8f), white + (1 - white) * rim * .65f);
        }
    return make_picture(pixels, ICON_SIZE, ICON_SIZE);
}

static float polygon_distance(const float (*corners)[2], int count, float x, float y) {
    float distance = 1e9f;
    int inside = 0;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        float ax = corners[i][0], ay = corners[i][1], bx = corners[j][0], by = corners[j][1];
        if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax) inside = !inside;
        float dx = bx - ax, dy = by - ay;
        float t = clampf(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1);
        distance = fminf(distance, hypotf(ax + t * dx - x, ay + t * dy - y));
    }
    return inside ? -distance : distance;
}

static Picture make_arrow(void) {
    static const float corners[][2] = {{1, 1}, {1, 16.2f}, {4.7f, 12.9f}, {7.1f, 18}, {9.4f, 17}, {7.1f, 12}, {12, 12}};
    static uint32_t pixels[ICON_SIZE * ICON_SIZE];
    for (int y = 0; y < ICON_SIZE; y++)
        for (int x = 0; x < ICON_SIZE; x++) {
            float d = 3.2f * polygon_distance(corners, ARRAY_SIZE(corners), (x + .5f) * 20 / ICON_SIZE,
                                              (y + .5f) * 20 / ICON_SIZE);
            pixels[y * ICON_SIZE + x] = grey(clampf(-d - 0.6f, 0, 1), clampf(2.8f - d, 0, 1));
        }
    return make_picture(pixels, ICON_SIZE, ICON_SIZE);
}

static void grow_letters(const uint8_t *letters, uint8_t *grown, int width, int height, int radius) {
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            uint8_t value = letters[y * width + x];
            if (!value) continue;
            for (int j = max(-radius, -y); j <= min(radius, height - 1 - y); j++)
                for (int i = max(-radius, -x); i <= min(radius, width - 1 - x); i++) {
                    uint8_t *target = &grown[(y + j) * width + x + i];
                    if (i * i + j * j <= radius * radius + 1 && *target < value) *target = value;
                }
        }
}

static Picture outline_letters(const uint32_t *bitmap, int width, int height, int radius) {
    Picture picture = {0};
    int count = width * height;
    uint8_t *letters = malloc(count), *outline = calloc(count, 1);
    uint32_t *pixels = malloc(count * sizeof *pixels);
    if (letters && outline && pixels) {
        for (int i = 0; i < count; i++) letters[i] = (uint8_t)(bitmap[i] >> 8);
        grow_letters(letters, outline, width, height, radius);
        for (int i = 0; i < count; i++) {
            float letter = letters[i] / 255.f, dark = outline[i] / 255.f;
            pixels[i] = grey(letter * .96f, dark * .85f + letter * .15f);
        }
        picture = make_picture(pixels, width, height);
    }
    free(letters);
    free(outline);
    free(pixels);
    return picture;
}

static Picture make_subtitle(const wchar_t *text, int window_width, int window_height) {
    const UINT FORMAT = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX;
    int font_size = (int)clampf(window_height * 0.03f * config.subtitle_scale, 12, 200);
    int padding = font_size / 5 + 2, max_width = window_width * 8 / 10;

    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontW(-font_size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH, font_name);
    HGDIOBJ old_font = SelectObject(dc, font);

    RECT needed = {0, 0, max_width, 0};
    DrawTextW(dc, text, -1, &needed, FORMAT | DT_CALCRECT);
    int width = min(needed.right, max_width) + 2 * padding, height = needed.bottom + 2 * padding;

    Picture picture = {0};
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB}};
    uint32_t *bits;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (bitmap) {
        HGDIOBJ old_bitmap = SelectObject(dc, bitmap);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        RECT area = {padding, padding, width - padding, height - padding};
        DrawTextW(dc, text, -1, &area, FORMAT);
        GdiFlush();
        picture = outline_letters(bits, width, height, font_size / 14 + 1);
        SelectObject(dc, old_bitmap);
        DeleteObject(bitmap);
    }
    SelectObject(dc, old_font);
    DeleteObject(font);
    DeleteDC(dc);
    return picture;
}

typedef struct {
    float x, y, u, v;
} Vertex;

static int create_pipeline(ID3D11Device *device) {
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, x), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    const D3D11_BUFFER_DESC vertices = {
        .ByteWidth = 4 * sizeof(Vertex),
        .Usage = D3D11_USAGE_DYNAMIC,
        .BindFlags = D3D11_BIND_VERTEX_BUFFER,
        .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
    };
    const D3D11_SAMPLER_DESC sampler = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .MaxAnisotropy = 1,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
    };
    D3D11_BLEND_DESC blend = {0};
    blend.RenderTarget[0] = (D3D11_RENDER_TARGET_BLEND_DESC){
        .BlendEnable = TRUE,
        .SrcBlend = D3D11_BLEND_ONE,
        .DestBlend = D3D11_BLEND_INV_SRC_ALPHA,
        .BlendOp = D3D11_BLEND_OP_ADD,
        .SrcBlendAlpha = D3D11_BLEND_ZERO,
        .DestBlendAlpha = D3D11_BLEND_ONE,
        .BlendOpAlpha = D3D11_BLEND_OP_ADD,
        .RenderTargetWriteMask =
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE,
    };
    const D3D11_RASTERIZER_DESC rasteriser = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
    const D3D11_DEPTH_STENCIL_DESC depth = {0};

    return SUCCEEDED(ID3D11Device_CreateDeferredContext(device, 0, &gfx.context)) &&
           SUCCEEDED(ID3D11Device_CreateVertexShader(device, VS, sizeof VS, NULL, &gfx.vertex_shader)) &&
           SUCCEEDED(ID3D11Device_CreatePixelShader(device, PS, sizeof PS, NULL, &gfx.pixel_shader)) &&
           SUCCEEDED(ID3D11Device_CreateInputLayout(device, elements, 2, VS, sizeof VS, &gfx.input_layout)) &&
           SUCCEEDED(ID3D11Device_CreateBuffer(device, &vertices, NULL, &gfx.vertices)) &&
           SUCCEEDED(ID3D11Device_CreateSamplerState(device, &sampler, &gfx.sampler)) &&
           SUCCEEDED(ID3D11Device_CreateBlendState(device, &blend, &gfx.blend)) &&
           SUCCEEDED(ID3D11Device_CreateRasterizerState(device, &rasteriser, &gfx.rasteriser)) &&
           SUCCEEDED(ID3D11Device_CreateDepthStencilState(device, &depth, &gfx.depth));
}

static int prepare_device(ID3D11Device *device) {
    if (gfx.device == device) return gfx.ready;
    memset(&gfx, 0, sizeof gfx);
    gfx.device = device;
    gfx.shown_version = -1;
    if (create_pipeline(device)) {
        gfx.dot = make_crosshair(0);
        gfx.ring = make_crosshair(1);
        gfx.arrow = make_arrow();
        gfx.ready = gfx.dot.view && gfx.ring.view;
        load_font();
    }
    log_line("overlay %s", gfx.ready ? "ready" : "failed");
    return gfx.ready;
}

static void update_subtitle_picture(int window_width, int window_height) {
    if (gfx.shown_version == subtitle_version && gfx.shown_window_height == window_height) return;
    static wchar_t text[ARRAY_SIZE(subtitle)];
    lock_state();
    gfx.shown_version = subtitle_version;
    wcscpy(text, subtitle);
    unlock_state();
    gfx.shown_window_height = window_height;
    free_picture(&gfx.subtitle);
    if (text[0]) gfx.subtitle = make_subtitle(text, window_width, window_height);
}

static void draw_picture(const Picture *picture, float x, float y, float width, float height, float window_width,
                         float window_height) {
    if (!picture->view) return;
    float left = (x - width / 2) / window_width * 2 - 1, right = (x + width / 2) / window_width * 2 - 1;
    float top = 1 - (y - height / 2) / window_height * 2, bottom = 1 - (y + height / 2) / window_height * 2;
    const Vertex corners[4] = {{left, top, 0, 0}, {right, top, 1, 0}, {left, bottom, 0, 1}, {right, bottom, 1, 1}};

    D3D11_MAPPED_SUBRESOURCE mapped;
    ID3D11Resource *buffer = (ID3D11Resource *)gfx.vertices;
    if (FAILED(ID3D11DeviceContext_Map(gfx.context, buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    memcpy(mapped.pData, corners, sizeof corners);
    ID3D11DeviceContext_Unmap(gfx.context, buffer, 0);
    ID3D11DeviceContext_PSSetShaderResources(gfx.context, 0, 1, &picture->view);
    ID3D11DeviceContext_Draw(gfx.context, 4, 0);
}

static void draw_everything(int pointer, float width, float height) {
    POINT mouse;
    if (pointer == POINTER_MOUSE && window_focused() && mouse_position(&mouse)) {
        float size = clampf(height / 30, 20, 90);
        draw_picture(&gfx.arrow, mouse.x + size * .45f, mouse.y + size * .45f, size, size, width, height);
    } else if (pointer == POINTER_RING) {
        float size = clampf(height / 50, 16, 90);
        draw_picture(&gfx.ring, width / 2, height / 2, size, size, width, height);
    } else if (pointer == POINTER_DOT) {
        float size = clampf(height / 150, 6, 90);
        draw_picture(&gfx.dot, width / 2, height / 2, size, size, width, height);
    }
    if (pointer != POINTER_MOUSE) {
        const Picture *text = &gfx.subtitle;
        draw_picture(text, width / 2, height * .93f - text->height / 2.f, (float)text->width, (float)text->height,
                     width, height);
    }
}

static void set_up_context(ID3D11RenderTargetView *target, float width, float height) {
    ID3D11DeviceContext *dc = gfx.context;
    const D3D11_VIEWPORT viewport = {0, 0, width, height, 0, 1};
    const UINT stride = sizeof(Vertex), offset = 0;
    ID3D11DeviceContext_OMSetRenderTargets(dc, 1, &target, NULL);
    ID3D11DeviceContext_OMSetDepthStencilState(dc, gfx.depth, 0);
    ID3D11DeviceContext_OMSetBlendState(dc, gfx.blend, NULL, ~0u);
    ID3D11DeviceContext_RSSetViewports(dc, 1, &viewport);
    ID3D11DeviceContext_RSSetState(dc, gfx.rasteriser);
    ID3D11DeviceContext_IASetInputLayout(dc, gfx.input_layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(dc, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_IASetVertexBuffers(dc, 0, 1, &gfx.vertices, &stride, &offset);
    ID3D11DeviceContext_VSSetShader(dc, gfx.vertex_shader, NULL, 0);
    ID3D11DeviceContext_PSSetShader(dc, gfx.pixel_shader, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(dc, 0, 1, &gfx.sampler);
}

static void draw_overlay(ID3D11Texture2D *back_buffer, int window_width, int window_height) {
    ID3D11Device *device;
    ID3D11Texture2D_GetDevice(back_buffer, &device);
    ID3D11RenderTargetView *target = NULL;
    int pointer = current_pointer;

    if (prepare_device(device)) {
        update_subtitle_picture(window_width, window_height);
        if (pointer != POINTER_NONE || gfx.subtitle.view)
            ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)back_buffer, NULL, &target);
    }
    if (target) {
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc(back_buffer, &desc);
        set_up_context(target, (float)desc.Width, (float)desc.Height);
        draw_everything(pointer, (float)window_width, (float)window_height);

        ID3D11CommandList *commands;
        if (SUCCEEDED(ID3D11DeviceContext_FinishCommandList(gfx.context, FALSE, &commands))) {
            ID3D11DeviceContext *immediate;
            ID3D11Device_GetImmediateContext(device, &immediate);
            ID3D11DeviceContext_ExecuteCommandList(immediate, commands, TRUE);
            ID3D11DeviceContext_Release(immediate);
            ID3D11CommandList_Release(commands);
        }
        ID3D11RenderTargetView_Release(target);
    }
    ID3D11Device_Release(device);
}

typedef HRESULT STDMETHODCALLTYPE PresentMethod(IDXGISwapChain *, UINT, UINT);
static PresentMethod *original_present;

static int is_game_swap_chain(IDXGISwapChain *swap_chain) {
    DXGI_SWAP_CHAIN_DESC desc;
    return SUCCEEDED(IDXGISwapChain_GetDesc(swap_chain, &desc)) && desc.OutputWindow == game_window() &&
           desc.SampleDesc.Count == 1;
}

static HRESULT STDMETHODCALLTYPE present(IDXGISwapChain *swap_chain, UINT sync_interval, UINT flags) {
    int width, height;
    ID3D11Texture2D *back_buffer;
    if (!(flags & DXGI_PRESENT_TEST) && window_size(&width, &height) && is_game_swap_chain(swap_chain) &&
        SUCCEEDED(IDXGISwapChain_GetBuffer(swap_chain, 0, &IID_ID3D11Texture2D, (void **)&back_buffer))) {
        draw_overlay(back_buffer, width, height);
        ID3D11Texture2D_Release(back_buffer);
    }
    return original_present(swap_chain, sync_interval, flags);
}

static IDXGIFactory *factory_of(ID3D11Device *device) {
    IDXGIDevice *dxgi_device = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory *factory = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device))) {
        if (SUCCEEDED(IDXGIDevice_GetAdapter(dxgi_device, &adapter))) {
            IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory, (void **)&factory);
            IDXGIAdapter_Release(adapter);
        }
        IDXGIDevice_Release(dxgi_device);
    }
    return factory;
}

void overlay_hook(ID3D11Texture2D *texture) {
    static int done;
    if (done || !texture) return;
    done = 1;

    ID3D11Device *device;
    ID3D11Texture2D_GetDevice(texture, &device);
    IDXGIFactory *factory = factory_of(device);
    HWND window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 16, 16, NULL, NULL, NULL, NULL);
    if (factory && window) {
        DXGI_SWAP_CHAIN_DESC desc = {
            .BufferDesc = {.Width = 16, .Height = 16, .Format = DXGI_FORMAT_R8G8B8A8_UNORM},
            .SampleDesc = {.Count = 1},
            .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
            .BufferCount = 1,
            .OutputWindow = window,
            .Windowed = TRUE,
            .SwapEffect = DXGI_SWAP_EFFECT_DISCARD,
        };
        IDXGISwapChain *swap_chain;
        if (SUCCEEDED(IDXGIFactory_CreateSwapChain(factory, (IUnknown *)device, &desc, &swap_chain))) {
            original_present = swap_chain->lpVtbl->Present;
            if (!replace_method((void **)&swap_chain->lpVtbl->Present, present)) original_present = NULL;
            IDXGISwapChain_Release(swap_chain);
        }
    }
    if (window) DestroyWindow(window);
    if (factory) IDXGIFactory_Release(factory);
    ID3D11Device_Release(device);
    log_line("overlay hook %s", original_present ? "installed" : "failed");
}
