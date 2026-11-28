/* Déclarations Win32 minimales (pas de SDK Windows : compilation freestanding). */
#ifndef BB_WIN32_H
#define BB_WIN32_H
#define WINAPI __attribute__((stdcall))
typedef void *HANDLE, *HMODULE, *HINSTANCE, *LPVOID, *FARPROC;
typedef unsigned long DWORD;
typedef int BOOL;
typedef unsigned int UINT_PTR, SOCKET;
#define INVALID_HANDLE_VALUE ((HANDLE)(long)-1)
#define INVALID_SOCKET ((SOCKET)~0u)

/* kernel32 */
DWORD   WINAPI GetModuleFileNameA(HMODULE, char *, DWORD);
HANDLE  WINAPI CreateFileA(const char *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
DWORD   WINAPI GetFileAttributesA(const char *);
BOOL    WINAPI ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
BOOL    WINAPI WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
DWORD   WINAPI GetFileSize(HANDLE, DWORD *);
DWORD   WINAPI SetFilePointer(HANDLE, long, long *, DWORD);
BOOL    WINAPI CloseHandle(HANDLE);
BOOL    WINAPI MoveFileExA(const char *, const char *, DWORD);
void *  WINAPI SetUnhandledExceptionFilter(void *);
BOOL    WINAPI VirtualProtect(void *, DWORD, DWORD, DWORD *);
BOOL    WINAPI FlushInstructionCache(HANDLE, const void *, DWORD);
HANDLE  WINAPI GetCurrentProcess(void);
HMODULE WINAPI LoadLibraryA(const char *);
FARPROC WINAPI GetProcAddress(HMODULE, const char *);
UINT_PTR WINAPI GetSystemDirectoryA(char *, unsigned);
HANDLE  WINAPI CreateThread(void *, DWORD, DWORD (WINAPI *)(void *), void *, DWORD, DWORD *);
void    WINAPI Sleep(DWORD);
DWORD   WINAPI GetTickCount(void);
BOOL    WINAPI QueryPerformanceCounter(void *);
BOOL    WINAPI QueryPerformanceFrequency(void *);
void    WINAPI InitializeCriticalSection(void *);
void    WINAPI EnterCriticalSection(void *);
void    WINAPI LeaveCriticalSection(void *);
HANDLE  WINAPI GetProcessHeap(void);
void   *WINAPI HeapAlloc(HANDLE, DWORD, DWORD);
int     WINAPI HeapFree(HANDLE, DWORD, void *);
BOOL    WINAPI DisableThreadLibraryCalls(HMODULE);
/* user32 */
int     WINAPI MessageBoxA(void *, const char *, const char *, unsigned);
/* ws2_32 */
struct in_addr_ { unsigned long s_addr; };
struct sockaddr_in_ { short sin_family; unsigned short sin_port; struct in_addr_ sin_addr; char zero[8]; };
struct hostent_ { char *h_name; char **h_aliases; short h_addrtype; short h_length; char **h_addr_list; };
typedef struct { unsigned fd_count; SOCKET fd_array[64]; } fd_set_;
struct timeval_ { long tv_sec, tv_usec; };
int     WINAPI WSAStartup(unsigned short, void *);
SOCKET  WINAPI socket(int, int, int);
int     WINAPI bind(SOCKET, const void *, int);
int     WINAPI listen(SOCKET, int);
SOCKET  WINAPI accept(SOCKET, void *, int *);
int     WINAPI connect(SOCKET, const void *, int);
int     WINAPI send(SOCKET, const char *, int, int);
int     WINAPI recv(SOCKET, char *, int, int);
int     WINAPI select(int, fd_set_ *, fd_set_ *, fd_set_ *, const struct timeval_ *);
int     WINAPI closesocket(SOCKET);
int     WINAPI setsockopt(SOCKET, int, int, const char *, int);
unsigned short WINAPI htons(unsigned short);
unsigned long  WINAPI inet_addr(const char *);
struct hostent_ *WINAPI gethostbyname(const char *);
#endif
