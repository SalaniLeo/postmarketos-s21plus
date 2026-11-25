/* Windows 64-bit strict FL11.0 device probe, without a Windows SDK/CRT.
 * ABI: https://learn.microsoft.com/windows/win32/api/d3d11/nf-d3d11-d3d11createdevice
 * This checks device creation only, not shader conformance or game rendering.
 */
typedef unsigned int UINT;
typedef int HRESULT;
typedef void *HANDLE;

struct unknown;
struct unknown_vtable {
   void *query_interface;
   void *add_ref;
   UINT (__stdcall *release)(struct unknown *);
};
struct unknown { const struct unknown_vtable *vtable; };

__declspec(dllimport) HRESULT __stdcall
D3D11CreateDevice(void *, UINT, void *, UINT, const UINT *, UINT, UINT,
                  struct unknown **, UINT *, struct unknown **);
__declspec(dllimport) HANDLE __stdcall GetStdHandle(UINT);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, UINT, UINT *, void *);
__declspec(dllimport) UINT __stdcall GetEnvironmentVariableA(const char *, char *, UINT);
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *, UINT, UINT, void *, UINT, UINT, HANDLE);
__declspec(dllimport) int __stdcall CloseHandle(HANDLE);
__declspec(dllimport) __declspec(noreturn) void __stdcall ExitProcess(UINT);

_Static_assert(sizeof(void *) == 8 && sizeof(UINT) == 4, "Windows 64-bit ABI required");

static void append(char **p, const char *s)
{
   while (*s)
      *(*p)++ = *s++;
}

static void hex(char **p, UINT value)
{
   append(p, "0x");
   for (int i = 7; i >= 0; i--)
      *(*p)++ = "0123456789abcdef"[(value >> (i * 4)) & 15];
}

void mainCRTStartup(void)
{
   const UINT requested = 0xb000; /* D3D_FEATURE_LEVEL_11_0 */
   UINT actual = 0;
   struct unknown *device = 0, *context = 0;
   HRESULT hr = D3D11CreateDevice(0, 1 /* HARDWARE */, 0, 0, &requested, 1,
                                  7 /* D3D11_SDK_VERSION */, &device, &actual, &context);
   const int passed = hr >= 0 && actual == requested && device && context;
   char output[160], *p = output;
   append(&p, "{\"hresult\":\"");
   hex(&p, (UINT)hr);
   append(&p, "\",\"feature_level\":\"");
   hex(&p, actual);
   append(&p, "\",\"device_created\":");
   append(&p, passed ? "true}\r\n" : "false}\r\n");
   UINT written = 0;
   int printed = WriteFile(GetStdHandle((UINT)-11), output, (UINT)(p - output), &written, 0);
   char path[512];
   UINT length = GetEnvironmentVariableA("T2S_D3D11_PROBE_RESULT", path, sizeof(path));
   if (length && length < sizeof(path)) {
      HANDLE file = CreateFileA(path, 0x40000000 /* GENERIC_WRITE */, 1, 0,
                                 2 /* CREATE_ALWAYS */, 0x80, 0);
      if (file != (HANDLE)(unsigned long long)-1) {
         printed = WriteFile(file, output, (UINT)(p - output), &written, 0);
         CloseHandle(file);
      } else {
         printed = 0;
      }
   }
   if (context)
      context->vtable->release(context);
   if (device)
      device->vtable->release(device);
   ExitProcess(!printed ? 2 : !passed);
}
