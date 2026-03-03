#include <iostream>
#include <Windows.h>
#include <TlHelp32.h>

DWORD GetPID(const char* processName)
{
	DWORD PID = 0;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) return 0;
	PROCESSENTRY32 pe{ sizeof(pe) };
	if (Process32First(snapshot, &pe))
	{
		do {
			if (_stricmp(pe.szExeFile, processName) == 0)
			{
				PID = pe.th32ProcessID;
				break;
			}
		} while (Process32Next(snapshot, &pe));
	}
	CloseHandle(snapshot);
	return PID;
}

uintptr_t GetModuleBase(DWORD PID, const char* moduleName)
{
	uintptr_t baseAddr = 0;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, PID);
	if (snapshot == INVALID_HANDLE_VALUE) return 0;
	MODULEENTRY32 me{ sizeof(me) };
	if (Module32First(snapshot, &me))
	{
		do {
			if (_stricmp(me.szModule, moduleName) == 0)
			{
				baseAddr = (uintptr_t)me.modBaseAddr;
				break;
			}
		} while (Module32Next(snapshot, &me));
	}
	CloseHandle(snapshot);
	return baseAddr;
}

bool WorldToScreen(float x, float y, float z, float& sx, float& sy, float matrix[16], int screenW, int screenH)
{
	float clipX = x * matrix[0] + y * matrix[4] + z * matrix[8] + matrix[12];
	float clipY = x * matrix[1] + y * matrix[5] + z * matrix[9] + matrix[13];
	float clipW = x * matrix[3] + y * matrix[7] + z * matrix[11] + matrix[15];

	if (clipW < 0.1f) return false;

	float ndcX = clipX / clipW;
	float ndcY = clipY / clipW;

	sx = (screenW / 2.0f) + (ndcX * screenW / 2.0f);
	sy = (screenH / 2.0f) - (ndcY * screenH / 2.0f);

	return true;
}

void DrawCrosshair(HDC hdc, int cx, int cy)
{
	HPEN pen = CreatePen(PS_SOLID, 2, RGB(0, 255, 0));
	HPEN old = (HPEN)SelectObject(hdc, pen);
	MoveToEx(hdc, cx - 10, cy, NULL);
	LineTo(hdc, cx + 10, cy);
	MoveToEx(hdc, cx, cy - 10, NULL);
	LineTo(hdc, cx, cy + 10);
	SelectObject(hdc, old);
	DeleteObject(pen);
}

int main()
{
	DWORD PID = GetPID("ac_client.exe");
	if (!PID) { printf("pid not found"); return 0; }
	printf("PID %lu\n", PID);

	uintptr_t baseAddr = GetModuleBase(PID, "ac_client.exe");
	if (!baseAddr) { printf("base not found"); return 0; }
	printf("base 0x%llX\n", baseAddr);

	uintptr_t localplayer = baseAddr + 0x17b0b8;
	uintptr_t localplayerhp = 0xEC;
	uintptr_t norecoil = 0xC0DB5;
	uintptr_t viewmatrixAddr = 0x0057AFE0;

	HANDLE hProcess = OpenProcess(PROCESS_ALL_ACCESS, false, PID);

	DWORD localPlayerAddr = 0;
	ReadProcessMemory(hProcess, (LPCVOID)localplayer, &localPlayerAddr, sizeof(localPlayerAddr), NULL);
	printf("local player address 0x%X\n", localPlayerAddr);

	DWORD entityListPtr = 0;
	ReadProcessMemory(hProcess, (LPCVOID)(baseAddr + 0x0018EFDC), &entityListPtr, sizeof(entityListPtr), NULL);
	uintptr_t entityListBase = entityListPtr + 0x8;
	printf("entityListBase 0x%llX\n", entityListBase);

	bool noRecoilOn = false;
	BYTE originalBytes[2];
	ReadProcessMemory(hProcess, (LPCVOID)(baseAddr + norecoil), &originalBytes, sizeof(originalBytes), NULL);

	HWND gameWnd = FindWindowA(NULL, "AssaultCube");
	if (!gameWnd) { printf("game window not found\n"); return 0; }

	RECT clientRect;
	GetClientRect(gameWnd, &clientRect);
	POINT topLeft = { 0, 0 };
	ClientToScreen(gameWnd, &topLeft);

	int screenW = clientRect.right;
	int screenH = clientRect.bottom;
	printf("client %dx%d at %d %d\n", screenW, screenH, topLeft.x, topLeft.y);

	WNDCLASSEXA wc = { sizeof(wc) };
	wc.lpfnWndProc = DefWindowProcA;
	wc.hInstance = GetModuleHandle(NULL);
	wc.lpszClassName = "overlay";
	RegisterClassExA(&wc);

	HWND overlay = CreateWindowExA(
		WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_LAYERED,
		"overlay", NULL, WS_POPUP | WS_VISIBLE,
		topLeft.x, topLeft.y, screenW, screenH,
		NULL, NULL, NULL, NULL
	);
	SetLayeredWindowAttributes(overlay, RGB(0, 0, 0), 0, LWA_COLORKEY);

	bool espOn = false;

	while (true)
	{
		MSG msg;
		while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
			DispatchMessage(&msg);

		if (GetAsyncKeyState(VK_F1) & 1) {
			int hp;
			ReadProcessMemory(hProcess, (LPCVOID)(localPlayerAddr + localplayerhp), &hp, sizeof(hp), NULL);
			printf("hp %d\n", hp);
		}
		else if (GetAsyncKeyState(VK_F2) & 1) {
			int hpChange = 1000;
			WriteProcessMemory(hProcess, (LPVOID)(localPlayerAddr + localplayerhp), &hpChange, sizeof(hpChange), NULL);
			printf("hp set to %d\n", hpChange);
		}
		else if (GetAsyncKeyState(VK_F3) & 1) {
			if (!noRecoilOn) {
				BYTE nops[] = { 0x90, 0x90 };
				WriteProcessMemory(hProcess, (LPVOID)(baseAddr + norecoil), nops, sizeof(nops), NULL);
				printf("no recoil on\n");
			}
			else {
				WriteProcessMemory(hProcess, (LPVOID)(baseAddr + norecoil), originalBytes, sizeof(originalBytes), NULL);
				printf("No recoil off\n");
			}
			noRecoilOn = !noRecoilOn;
		}
		else if (GetAsyncKeyState(VK_F4) & 1) {
			espOn = !espOn;
			printf("ESP %s\n", espOn ? "ON" : "OFF");
		}

		HDC hdc = GetDC(overlay);

		HBRUSH blackBrush = CreateSolidBrush(RGB(0, 0, 0));
		RECT r = { 0, 0, screenW, screenH };
		FillRect(hdc, &r, blackBrush);
		DeleteObject(blackBrush);

		DrawCrosshair(hdc, screenW / 2, screenH / 2);

		if (espOn) {
			float mat[16];
			ReadProcessMemory(hProcess, (LPCVOID)viewmatrixAddr, &mat, sizeof(mat), NULL);

			int drawn = 0;
			for (int i = 0; i < 32; i++) {
				DWORD entityAddr = 0;
				ReadProcessMemory(hProcess, (LPCVOID)(entityListBase + i * 4), &entityAddr, sizeof(entityAddr), NULL);
				if (!entityAddr || entityAddr == localPlayerAddr) continue;
				if (entityAddr < 0x10000) continue;

				float x, y, z;
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x28), &x, sizeof(x), NULL);
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x2C), &y, sizeof(y), NULL);
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x30), &z, sizeof(z), NULL);

				float hx, hy, hz;
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x04), &hx, sizeof(hx), NULL);
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x08), &hy, sizeof(hy), NULL);
				ReadProcessMemory(hProcess, (LPCVOID)(entityAddr + 0x0C), &hz, sizeof(hz), NULL);

				float feetSx, feetSy, headSx, headSy;
				if (WorldToScreen(x, y, z, feetSx, feetSy, mat, screenW, screenH) &&
					WorldToScreen(hx, hy, hz, headSx, headSy, mat, screenW, screenH))
				{
					if (headSx > 0 && headSx < screenW && headSy > 0 && headSy < screenH)
					{
						float height = feetSy - headSy;
						float width = height / 2.0f;
						float centerX = (headSx + feetSx) / 2.0f;

						HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 0));
						HPEN old = (HPEN)SelectObject(hdc, pen);
						HBRUSH nullBrush = (HBRUSH)GetStockObject(NULL_BRUSH);
						HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, nullBrush);

						Rectangle(hdc,
							(int)(centerX - width / 2),
							(int)headSy,
							(int)(centerX + width / 2),
							(int)feetSy
						);

						SelectObject(hdc, old);
						SelectObject(hdc, oldBrush);
						DeleteObject(pen);
						drawn++;
					}
				}
			}
		}

		ReleaseDC(overlay, hdc);
		Sleep(10);
	}
}