// DllFromMem.cpp: implementation of the CDllFromMem class.
//
//////////////////////////////////////////////////////////////////////

#include "pch.h"
#include "DllFromMem.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CDllFromMem::CDllFromMem()
{
	m_hBaseAddress=NULL;
	m_hInstance=NULL;
	m_ntHead=NULL;
	m_dllMain=NULL;
	m_bInitialized=FALSE;
}

CDllFromMem::~CDllFromMem()
{
	FreeLoadedLibrary();
}

void CDllFromMem::FreeLoadedLibrary()
{
	if (m_hBaseAddress)
	{
		if (m_bInitialized && m_dllMain)
		{
			m_dllMain((HINSTANCE)m_hBaseAddress,DLL_PROCESS_DETACH,NULL);
		}
		VirtualFree(m_hBaseAddress,0,MEM_RELEASE);
		m_hBaseAddress=NULL;
	}
	m_ntHead=NULL;
	m_dllMain=NULL;
	m_bInitialized=FALSE;
}

HANDLE CDllFromMem::LoadLibraryFromRs(HINSTANCE hInstance,LPCTSTR lpType,LPCTSTR lpName)
{
	FreeLoadedLibrary();
	m_hInstance=hInstance;

	HRSRC hrec=FindResource(hInstance,lpName,lpType);
	if (!hrec) return NULL;
	DWORD dwResSize=SizeofResource(hInstance,hrec);
	HGLOBAL hResLoad=LoadResource(hInstance,hrec);
	if (!hResLoad) return NULL;
	unsigned char *LockRes=(unsigned char *)LockResource(hResLoad);
	if (!LockRes || dwResSize < sizeof(IMAGE_DOS_HEADER)) return NULL;

	IMAGE_DOS_HEADER *dosHead=(IMAGE_DOS_HEADER*)LockRes;
	if (dosHead->e_magic!=0x5a4d || dosHead->e_lfanew < 0 ||
		(DWORD)dosHead->e_lfanew + sizeof(IMAGE_NT_HEADERS) > dwResSize)
	{
		MessageBox(NULL,_T("The specific resource is not DLL file."),_T("Load DLL error !"),MB_OK|MB_ICONERROR);
		return NULL;
	}

	m_ntHead=(IMAGE_NT_HEADERS *)(dosHead->e_lfanew+(DWORD_PTR)dosHead);
	if (m_ntHead->Signature!=0x4550)
	{
		MessageBox(NULL,_T("The specific resource is not DLL file."),_T("Load DLL error !"),MB_OK|MB_ICONERROR);
		m_ntHead=NULL;
		return NULL;
	}

	DWORD SizeOfImage=m_ntHead->OptionalHeader.SizeOfImage;
	m_hBaseAddress=VirtualAlloc((LPVOID)(m_ntHead->OptionalHeader.ImageBase),SizeOfImage,MEM_RESERVE,PAGE_EXECUTE_READWRITE);
	if (!m_hBaseAddress)
	{
		m_hBaseAddress=VirtualAlloc(NULL,SizeOfImage,MEM_RESERVE,PAGE_EXECUTE_READWRITE);
	}
	if (!m_hBaseAddress)
	{
		m_ntHead=NULL;
		return NULL;
	}
	if (!VirtualAlloc(m_hBaseAddress,SizeOfImage,MEM_COMMIT,PAGE_EXECUTE_READWRITE))
	{
		FreeLoadedLibrary();
		return NULL;
	}
	
	DWORD SizeOfHeaders=m_ntHead->OptionalHeader.SizeOfHeaders;
	if (SizeOfHeaders > dwResSize || SizeOfHeaders > SizeOfImage)
	{
		FreeLoadedLibrary();
		return NULL;
	}
	memcpy(m_hBaseAddress,LockRes,SizeOfHeaders);
	m_ntHead=(IMAGE_NT_HEADERS *)(dosHead->e_lfanew+(DWORD_PTR)m_hBaseAddress);

	IMAGE_SECTION_HEADER *sectionHead=IMAGE_FIRST_SECTION(m_ntHead);
	int NumberOfSections=m_ntHead->FileHeader.NumberOfSections;
	LPVOID desc,src;
	DWORD iSize;
	for (int i=0;i<NumberOfSections;i++)
	{
		if (sectionHead[i].SizeOfRawData==0) continue;
		if (sectionHead[i].PointerToRawData + sectionHead[i].SizeOfRawData > dwResSize)
		{
			FreeLoadedLibrary();
			return NULL;
		}
		src=LockRes+sectionHead[i].PointerToRawData;
		desc=(LPVOID)((DWORD_PTR)m_hBaseAddress+sectionHead[i].VirtualAddress);
		iSize=sectionHead[i].SizeOfRawData;
		if (sectionHead[i].Misc.VirtualSize > 0 && sectionHead[i].Misc.VirtualSize < iSize)
			iSize=sectionHead[i].Misc.VirtualSize;
		memcpy(desc,src,iSize);
	}

	if (m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress)
	{
		DWORD_PTR relocation=(DWORD_PTR)m_hBaseAddress-m_ntHead->OptionalHeader.ImageBase;
		if (relocation != 0)
		{
			IMAGE_BASE_RELOCATION *relocationAddress=
				(IMAGE_BASE_RELOCATION*)(m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress+(DWORD_PTR)m_hBaseAddress);
			
			while (relocationAddress->VirtualAddress!=0)
			{
				if (relocationAddress->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION)) break;
				LPVOID rva=(LPVOID)((DWORD_PTR)m_hBaseAddress+relocationAddress->VirtualAddress);
				DWORD BlockNum=(relocationAddress->SizeOfBlock-sizeof(IMAGE_BASE_RELOCATION))/sizeof(WORD);
				WORD *Offset=(WORD *)((DWORD_PTR)relocationAddress+sizeof(IMAGE_BASE_RELOCATION));
				for (DWORD i=0;i<BlockNum;i++)
				{
					int type = (Offset[i] >> 12);
					if (type == IMAGE_REL_BASED_HIGHLOW)
					{
						DWORD *tmp=(DWORD*)((Offset[i]&0xFFF)+(DWORD_PTR)rva);
						*tmp += (DWORD)relocation;
					}
#ifdef _WIN64
					else if (type == IMAGE_REL_BASED_DIR64)
					{
						ULONGLONG *tmp=(ULONGLONG*)((Offset[i]&0xFFF)+(DWORD_PTR)rva);
						*tmp += (ULONGLONG)relocation;
					}
#endif
				}
				relocationAddress=(IMAGE_BASE_RELOCATION*)((DWORD_PTR)relocationAddress+relocationAddress->SizeOfBlock);
			}
		}
	}

	CHAR MsgError[256]={0};
	if (m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress)
	{
		HMODULE lib;
		IMAGE_THUNK_DATA *IAT,*INTable;
		IMAGE_IMPORT_BY_NAME *IatByName;
		IMAGE_IMPORT_DESCRIPTOR *importAdd=
			(IMAGE_IMPORT_DESCRIPTOR *)((DWORD_PTR)m_hBaseAddress+m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
		
		while(importAdd->Name)
		{
			LPCSTR dllName=(LPCSTR)(importAdd->Name+(DWORD_PTR)m_hBaseAddress);
			lib=LoadLibraryA(dllName);
			if (lib==NULL)
			{
				wsprintfA(MsgError,"Load DLL %s Error !",dllName);
				MessageBoxA(NULL,MsgError,"Error",MB_OK|MB_ICONERROR);
				FreeLoadedLibrary();
				return NULL;
			}
			IAT=(IMAGE_THUNK_DATA *)(importAdd->FirstThunk+(DWORD_PTR)m_hBaseAddress);
			INTable=(IMAGE_THUNK_DATA *)
				((importAdd->OriginalFirstThunk?importAdd->OriginalFirstThunk:importAdd->FirstThunk)+(DWORD_PTR)m_hBaseAddress);
			while (INTable->u1.AddressOfData)
			{
				FARPROC func=NULL;
				if (!IMAGE_SNAP_BY_ORDINAL(INTable->u1.Ordinal))
				{
					IatByName=(IMAGE_IMPORT_BY_NAME *)((DWORD_PTR)INTable->u1.AddressOfData+(DWORD_PTR)m_hBaseAddress);
					func=GetProcAddress(lib,(LPCSTR)(IatByName->Name));
				}
				else
				{
					func=GetProcAddress(lib,(LPCSTR)IMAGE_ORDINAL(INTable->u1.Ordinal));
				}
				if (!func)
				{
					FreeLoadedLibrary();
					return NULL;
				}
				IAT->u1.Function=(DWORD_PTR)func;
				INTable++;
				IAT++;
			}
			importAdd++;
		}
	}

	if (m_ntHead->OptionalHeader.AddressOfEntryPoint)
	{
		m_dllMain=(myDllMain)(m_ntHead->OptionalHeader.AddressOfEntryPoint+(DWORD_PTR)m_hBaseAddress);
		if (!m_dllMain((HINSTANCE)m_hBaseAddress,DLL_PROCESS_ATTACH,NULL))
		{
			FreeLoadedLibrary();
			return NULL;
		}
		m_bInitialized=TRUE;
	}
	return m_hBaseAddress;
}

FARPROC CDllFromMem::GetProcAddressFromRs(LPCSTR lpProcName)
{
	if (!m_hBaseAddress || !m_ntHead) return NULL;

	DWORD exportRva=m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
	DWORD exportSize=m_ntHead->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
	if (exportRva==0) return NULL;

	IMAGE_EXPORT_DIRECTORY *ExportTable=(IMAGE_EXPORT_DIRECTORY *)(exportRva+(DWORD_PTR)m_hBaseAddress);
	DWORD *ExportNameAddress=(DWORD*)(ExportTable->AddressOfNames+(DWORD_PTR)m_hBaseAddress);
	WORD *AddressOfNameOrdinals=(WORD*)(ExportTable->AddressOfNameOrdinals+(DWORD_PTR)m_hBaseAddress);
	DWORD *AddressOfFunction=(DWORD*)(ExportTable->AddressOfFunctions+(DWORD_PTR)m_hBaseAddress);
	
	DWORD funcRva=0;
	if ((DWORD_PTR)lpProcName > 0xFFFF)
	{
		for (DWORD j=0;j<ExportTable->NumberOfNames;j++)
		{
			char *ExportName=(char *)((DWORD_PTR)ExportNameAddress[j]+(DWORD_PTR)m_hBaseAddress);
			if (!_stricmp(lpProcName,ExportName))
			{
				WORD ordIndex=AddressOfNameOrdinals[j];
				if (ordIndex >= ExportTable->NumberOfFunctions) return NULL;
				funcRva=AddressOfFunction[ordIndex];
				break;
			}
		}
	}
	else
	{
		DWORD ord=(DWORD)(DWORD_PTR)lpProcName;
		if (ord < ExportTable->Base) return NULL;
		DWORD j=ord-ExportTable->Base;
		if (j >= ExportTable->NumberOfFunctions) return NULL;
		funcRva=AddressOfFunction[j];
	}

	if (funcRva==0) return NULL;
	// 转发导出（如 "KERNEL32.Sleep"）暂不支持直接返回函数指针，避免调用崩溃
	if (funcRva >= exportRva && funcRva < exportRva + exportSize) return NULL;

	return (FARPROC)(funcRva+(DWORD_PTR)m_hBaseAddress);
}