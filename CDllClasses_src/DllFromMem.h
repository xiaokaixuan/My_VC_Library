// DllFromMem.h: interface for the CDllFromMem class.
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_DLLFROMMEM_H__233D9B97_BA88_48C7_AC00_03525B40C7F1__INCLUDED_)
#define AFX_DLLFROMMEM_H__233D9B97_BA88_48C7_AC00_03525B40C7F1__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000


typedef BOOL (WINAPI *myDllMain)(
								 HINSTANCE hinstDLL,  // handle to the DLL module
								 DWORD fdwReason,     // reason for calling function
								 LPVOID lpvReserved   // reserved
);

class CDllFromMem  
{
public:
	CDllFromMem();
	virtual ~CDllFromMem();
	HANDLE LoadLibraryFromRs(HINSTANCE hInstance,LPCTSTR lpType,LPCTSTR lpName);
	FARPROC GetProcAddressFromRs(LPCSTR lpProcName);
	
private:
	void FreeLoadedLibrary();

	HANDLE m_hBaseAddress;
	HINSTANCE m_hInstance;
	IMAGE_NT_HEADERS *m_ntHead;
	myDllMain m_dllMain;
	BOOL m_bInitialized;
};

/* Example
	typedef int (*FN_Slamware_Connect)(const char* str, int value);
	CDllFromMem memdll;
	memdll.LoadLibraryFromRs(AfxGetInstanceHandle(), RT_RCDATA, MAKEINTRESOURCE(IDR_RCDATA1));
	FN_Slamware_Connect slamware_Connect = (FN_Slamware_Connect)memdll.GetProcAddressFromRs("Slamware_Connect");
	slamware_Connect("This is a test", 1);
*/

#endif // !defined(AFX_DLLFROMMEM_H__233D9B97_BA88_48C7_AC00_03525B40C7F1__INCLUDED_)
