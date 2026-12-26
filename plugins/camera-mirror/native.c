/* Camera Mirror: flips the "mirrored" flag of your own camera preview in Discord Phoenix.
 * Only memory of the running process changes; unloading the plugin restores it. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <string.h>

typedef struct {
   uint32_t  version;
   uintptr_t context;
   void (*log)(uintptr_t context, uint32_t level, const uint8_t *text, size_t len);
   /* the rest of SunbirdApi is not used */
} Api;

#define KNOWN_RVA 0x49A8759u
#define SITE_LEN 12

/* mov r12b, al; mov bl, dl; mov byte [rbp+0xaf7], 1 */
static const uint8_t ORIGINAL[SITE_LEN] = {0x41,0x88,0xc4, 0x88,0xd3, 0xc6,0x85,0xf7,0x0a,0x00,0x00,0x01};

/* Sunbird passes Api only for the call to init, so keep copies of what is used later. */
static Api api;
static uint8_t *site, *cave;
static uint8_t patched[SITE_LEN];
static int active;

static void say(uint32_t level, const char *text) {
   if (api.log) api.log(api.context, level, (const uint8_t *)text, strlen(text));
}

/* The known address first, then a search that must give exactly one match. */
static uint8_t *find_site(void) {
   uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
   IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
   IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
   uint8_t *found = NULL;
   int matches = 0;

   if ((size_t)KNOWN_RVA + SITE_LEN <= nt->OptionalHeader.SizeOfImage) {
      MEMORY_BASIC_INFORMATION info;
      uint8_t *known = base + KNOWN_RVA;
      if (VirtualQuery(known, &info, sizeof info) && info.State == MEM_COMMIT &&
          (info.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
          !memcmp(known, ORIGINAL, SITE_LEN))
         return known;
   }
   for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
      if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
      if (section->Misc.VirtualSize < SITE_LEN) continue;
      uint8_t *at = base + section->VirtualAddress;
      uint8_t *end = at + section->Misc.VirtualSize - SITE_LEN + 1;
      /* memchr skips to candidates, which is much faster than comparing every byte. */
      while ((at = memchr(at, ORIGINAL[0], (size_t)(end - at))) != NULL) {
         if (!memcmp(at, ORIGINAL, SITE_LEN)) {
            found = at;
            if (++matches > 1) return NULL;
         }
         at++;
      }
   }
   return matches == 1 ? found : NULL;
}

/* A free page within reach of a 5-byte jmp. */
static uint8_t *alloc_near(uint8_t *target) {
   SYSTEM_INFO system;
   GetSystemInfo(&system);
   uintptr_t step = system.dwAllocationGranularity;
   uintptr_t middle = (uintptr_t)target & ~(step - 1);
   for (uintptr_t distance = step; distance < 0x70000000u; distance += step) {
      uint8_t *page = NULL;
      if (middle > distance)
         page = VirtualAlloc((void *)(middle - distance), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
      if (!page)
         page = VirtualAlloc((void *)(middle + distance), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
      if (page) return page;
   }
   return NULL;
}

static void jump(uint8_t *from, const uint8_t *to) {
   int32_t offset = (int32_t)(to - (from + 5));
   from[0] = 0xe9;
   memcpy(from + 1, &offset, 4);
}

static int build_cave(void) {
   static const uint8_t BODY[] = {
      0x41,0x88,0xc4,                          /* mov r12b, al */
      0x9c,                                    /* pushfq */
      0x80,0xf2,0x01,                          /* xor dl, 1  (flip mirrored) */
      0x9d,                                    /* popfq */
      0x88,0xd3,                               /* mov bl, dl */
      0xc6,0x85,0xf7,0x0a,0x00,0x00,0x01,      /* mov byte [rbp+0xaf7], 1 */
   };
   DWORD old;
   cave = alloc_near(site);
   if (!cave) return 0;
   memcpy(cave, BODY, sizeof BODY);
   jump(cave + sizeof BODY, site + SITE_LEN);
   if (!VirtualProtect(cave, 4096, PAGE_EXECUTE_READ, &old)) return 0;
   FlushInstructionCache(GetCurrentProcess(), cave, 4096);
   memset(patched, 0x90, SITE_LEN);
   int32_t offset = (int32_t)(cave - (site + 5));
   patched[0] = 0xe9;
   memcpy(patched + 1, &offset, 4);
   return 1;
}

/* Swaps the bytes while the other threads are stopped outside of them.
 * Nothing here may allocate or log: a stopped thread can hold those locks. */
static int swap(const uint8_t *from, const uint8_t *to) {
   static HANDLE threads[2048];
   for (int attempt = 0; attempt < 50; attempt++) {
      int count = 0, busy = 0, ok = 0;
      HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
      if (snapshot == INVALID_HANDLE_VALUE) return 0;
      THREADENTRY32 entry = {.dwSize = sizeof entry};
      for (BOOL more = Thread32First(snapshot, &entry); more && count < 2048;
           more = Thread32Next(snapshot, &entry)) {
         if (entry.th32OwnerProcessID != GetCurrentProcessId() ||
             entry.th32ThreadID == GetCurrentThreadId())
            continue;
         HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
         if (thread) threads[count++] = thread;
      }
      CloseHandle(snapshot);
      for (int i = 0; i < count; i++) {
         CONTEXT context = {.ContextFlags = CONTEXT_CONTROL};
         if (SuspendThread(threads[i]) == (DWORD)-1) continue;
         if (GetThreadContext(threads[i], &context) &&
             context.Rip > (DWORD64)site && context.Rip < (DWORD64)(site + SITE_LEN))
            busy = 1;
      }
      DWORD old;
      if (!busy && !memcmp(site, from, SITE_LEN) &&
          VirtualProtect(site, SITE_LEN, PAGE_EXECUTE_READWRITE, &old)) {
         memcpy(site, to, SITE_LEN);
         VirtualProtect(site, SITE_LEN, old, &old);
         FlushInstructionCache(GetCurrentProcess(), site, SITE_LEN);
         ok = 1;
      }
      for (int i = 0; i < count; i++) {
         ResumeThread(threads[i]);
         CloseHandle(threads[i]);
      }
      if (!busy) return ok;
      Sleep(5);
   }
   return 0;
}

__declspec(dllexport) int sunbird_native_init(const Api *given) {
   if (!given || given->version != 1) return 1;
   api = *given;
   if (active) return 0;
   if (!site) site = find_site();
   if (!site) {
      say(0, "camera preview code not found: this Discord build is not supported. Nothing changed.");
      return 2;
   }
   if (!cave && !build_cave()) {
      say(0, "could not allocate memory for the patch. Nothing changed.");
      return 3;
   }
   if (!swap(ORIGINAL, patched)) {
      say(0, "could not patch the camera preview. Nothing changed.");
      return 4;
   }
   active = 1;
   say(2, "camera preview mirroring flipped");
   return 0;
}

__declspec(dllexport) void sunbird_native_unload(void) {
   if (!active) return;
   if (swap(patched, ORIGINAL)) {
      active = 0;
      say(2, "camera preview restored");
   } else {
      say(1, "could not restore the camera preview; restart Discord");
   }
}
