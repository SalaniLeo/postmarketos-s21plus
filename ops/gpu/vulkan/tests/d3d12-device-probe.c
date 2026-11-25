/* Windows 64-bit D3D12 device probe, without a Windows SDK/CRT.
 * Checks feature levels 12_1..11_0 (D3D12CreateDevice with NULL out = support check),
 * creates the highest device and reads OPTIONS + shader model. No GPU work is submitted.
 */
typedef unsigned int UINT;
typedef int HRESULT;
typedef void *HANDLE;
typedef struct { UINT a; unsigned short b, c; unsigned char d[8]; } GUID;

struct unknown;
struct device_vtable {
   void *query_interface;
   void *add_ref;
   UINT (*release)(struct unknown *);
   void *object[4];
   void *rest[6];
   HRESULT (*check_feature_support)(struct unknown *, UINT, void *, UINT); /* index 13 */
};
struct unknown { const struct device_vtable *vtable; };

__declspec(dllimport) HRESULT D3D12CreateDevice(void *, UINT, const GUID *, void **);
__declspec(dllimport) HANDLE GetStdHandle(UINT);
__declspec(dllimport) int WriteFile(HANDLE, const void *, UINT, UINT *, void *);
__declspec(dllimport) UINT GetEnvironmentVariableA(const char *, char *, UINT);
__declspec(dllimport) HANDLE CreateFileA(const char *, UINT, UINT, void *, UINT, UINT, HANDLE);
__declspec(dllimport) int CloseHandle(HANDLE);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(UINT);

static const GUID iid_device = {0x189819f1, 0x1db6, 0x4b57, {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};

void *memset(void *d, int c, unsigned long long n)
{
   volatile unsigned char *q = d;
   while (n--)
      *q++ = (unsigned char)c;
   return d;
}

static void append(char **p, const char *s)
{
   while (*s)
      *(*p)++ = *s++;
}

static void hex(char **p, UINT value)
{
   append(p, "\"0x");
   for (int i = 7; i >= 0; i--)
      *(*p)++ = "0123456789abcdef"[(value >> (i * 4)) & 15];
   append(p, "\"");
}

static void mib(char **p, unsigned long long v)
{
   char tmp[24];
   int n = 0;
   v >>= 20;
   do { tmp[n++] = '0' + v % 10; v /= 10; } while (v);
   while (n) *(*p)++ = tmp[--n];
}

struct com { void **vtable; };
__declspec(dllimport) HRESULT CreateDXGIFactory1(const GUID *, void **);
static const GUID iid_factory1 = {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
static const GUID iid_adapter3 = {0x645967a4, 0x1392, 0x4310, {0xa7, 0x98, 0x80, 0x53, 0xce, 0x3e, 0x93, 0xfd}};

static void dxgi_info(char **p)
{
   struct com *factory = 0, *adapter = 0, *adapter3 = 0;
   append(p, ",\"dxgi\":{");
   if (CreateDXGIFactory1(&iid_factory1, (void **)&factory) < 0) { append(p, "\"error\":\"factory\"}"); return; }
   if (((HRESULT (*)(void *, UINT, void **))factory->vtable[7])(factory, 0, (void **)&adapter) < 0) { append(p, "\"error\":\"adapter\"}"); return; }
   unsigned long long desc[38] = {0}; /* DXGI_ADAPTER_DESC1, 304 bytes */
   ((HRESULT (*)(void *, void *))adapter->vtable[10])(adapter, desc);
   append(p, "\"dedicated_video_mib\":"); mib(p, desc[34]);
   append(p, ",\"dedicated_system_mib\":"); mib(p, desc[35]);
   append(p, ",\"shared_system_mib\":"); mib(p, desc[36]);
   if (((HRESULT (*)(void *, const GUID *, void **))adapter->vtable[0])(adapter, &iid_adapter3, (void **)&adapter3) >= 0) {
      for (UINT g = 0; g < 2; g++) {
         unsigned long long info[4] = {0};
         HRESULT hr = ((HRESULT (*)(void *, UINT, UINT, void *))adapter3->vtable[14])(adapter3, 0, g, info);
         append(p, g ? ",\"non_local\":{\"hr\":" : ",\"local\":{\"hr\":");
         hex(p, (UINT)hr);
         append(p, ",\"budget_mib\":"); mib(p, info[0]);
         append(p, ",\"usage_mib\":"); mib(p, info[1]);
         append(p, "}");
      }
   }
   append(p, "}");
}

void mainCRTStartup(void)
{
   static const UINT levels[] = {0xc100, 0xc000, 0xb100, 0xb000};
   char output[2048], *p = output;
   UINT best = 0;
   append(&p, "{\"support\":{");
   for (int i = 0; i < 4; i++) {
      HRESULT hr = D3D12CreateDevice(0, levels[i], &iid_device, 0);
      if (i) append(&p, ",");
      hex(&p, levels[i]);
      append(&p, ":");
      hex(&p, (UINT)hr);
      if (hr >= 0 && !best)
         best = levels[i];
   }
   append(&p, "},\"created_level\":");
   hex(&p, best);
   struct unknown *device = 0;
   HRESULT hr = best ? D3D12CreateDevice(0, best, &iid_device, (void **)&device) : (HRESULT)0x80004005;
   append(&p, ",\"create_hresult\":");
   hex(&p, (UINT)hr);
   int passed = hr >= 0 && device;
   if (passed) {
      UINT options[15] = {0};
      HRESULT ohr = device->vtable->check_feature_support(device, 0, options, sizeof(options));
      append(&p, ",\"options_hresult\":");
      hex(&p, (UINT)ohr);
      append(&p, ",\"options\":[");
      for (int i = 0; i < 15; i++) {
         if (i) append(&p, ",");
         hex(&p, options[i]);
      }
      UINT sm = 0x66;
      HRESULT shr = device->vtable->check_feature_support(device, 7, &sm, sizeof(sm));
      append(&p, "],\"shader_model_hresult\":");
      hex(&p, (UINT)shr);
      append(&p, ",\"shader_model\":");
      hex(&p, sm);
      UINT arch[4] = {0}; /* NodeIndex, TileBasedRenderer, UMA, CacheCoherentUMA */
      HRESULT ahr = device->vtable->check_feature_support(device, 1, arch, sizeof(arch));
      append(&p, ",\"architecture_hresult\":");
      hex(&p, (UINT)ahr);
      append(&p, ",\"tile_based\":");
      hex(&p, arch[1]);
      append(&p, ",\"uma\":");
      hex(&p, arch[2]);
      append(&p, ",\"cache_coherent_uma\":");
      hex(&p, arch[3]);
      dxgi_info(&p);
   }
   append(&p, passed ? ",\"device_created\":true}\r\n" : ",\"device_created\":false}\r\n");
   UINT written = 0;
   int printed = WriteFile(GetStdHandle((UINT)-11), output, (UINT)(p - output), &written, 0);
   char path[512];
   UINT length = GetEnvironmentVariableA("T2S_D3D12_PROBE_RESULT", path, sizeof(path));
   if (length && length < sizeof(path)) {
      HANDLE file = CreateFileA(path, 0x40000000, 1, 0, 2, 0x80, 0);
      if (file != (HANDLE)(unsigned long long)-1) {
         printed = WriteFile(file, output, (UINT)(p - output), &written, 0);
         CloseHandle(file);
      } else {
         printed = 0;
      }
   }
   if (device)
      device->vtable->release(device);
   ExitProcess(!printed ? 2 : !passed);
}
