//==============================
//	FilePick.h
//	the modern Windows open/save/folder dialog
//==============================
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstring>
#include <string>
#include <vector>

namespace FilePick
{
	enum Kind { OPEN, SAVE, FOLDER };

	inline std::wstring Wide(const char *s, int len = -1)
	{
		int n = MultiByteToWideChar(CP_ACP, 0, s, len, NULL, 0);
		std::wstring w(n, 0);
		MultiByteToWideChar(CP_ACP, 0, s, len, &w[0], n);
		if (len == -1 && n)
			w.resize(n - 1);
		return w;
	}

	// the program has no manifest, so borrow shell32's to get current-looking controls
	struct VisualStyle
	{
		HANDLE context = INVALID_HANDLE_VALUE;
		ULONG_PTR cookie = 0;
		VisualStyle()
		{
			wchar_t dll[MAX_PATH];
			GetSystemDirectoryW(dll, MAX_PATH);
			wcscat_s(dll, L"\\shell32.dll");
			ACTCTXW act = { sizeof(act) };
			act.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
			act.lpSource = dll;
			act.lpResourceName = MAKEINTRESOURCEW(124);
			context = CreateActCtxW(&act);
			if (context != INVALID_HANDLE_VALUE)
				ActivateActCtx(context, &cookie);
		}
		~VisualStyle()
		{
			if (context == INVALID_HANDLE_VALUE)
				return;
			if (cookie)
				DeactivateActCtx(0, cookie);
			ReleaseActCtx(context);
		}
	};

	// filter is in the OPENFILENAME form: "name\0*.ext\0...\0\0"
	// path may hold a suggested file on entry, and holds the choice on success
	inline bool Show(HWND owner, Kind kind, std::string &path, const char *dir, const char *filter, const char *title)
	{
		VisualStyle style;
		HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		bool chosen = false;
		IFileDialog *dlg = NULL;

		if (SUCCEEDED(CoCreateInstance(kind == SAVE ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
			NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
		{
			DWORD options = 0;
			dlg->GetOptions(&options);
			options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
			if (kind == FOLDER)
				options |= FOS_PICKFOLDERS;
			dlg->SetOptions(options);

			std::vector<std::wstring> text;
			for (const char *f = filter; f && *f; f += strlen(f) + 1)
				text.push_back(Wide(f));
			std::vector<COMDLG_FILTERSPEC> specs;
			for (size_t i = 0; i + 1 < text.size(); i += 2)
				specs.push_back({ text[i].c_str(), text[i + 1].c_str() });
			if (!specs.empty())
			{
				dlg->SetFileTypes((UINT)specs.size(), specs.data());
				size_t dot = text[1].find(L"*.");
				if (dot != std::wstring::npos && text[1] != L"*.*")
					dlg->SetDefaultExtension(text[1].c_str() + dot + 2);
			}
			if (title)
				dlg->SetTitle(Wide(title).c_str());

			if (dir && *dir)
			{
				IShellItem *folder = NULL;
				if (SUCCEEDED(SHCreateItemFromParsingName(Wide(dir).c_str(), NULL, IID_PPV_ARGS(&folder))))
				{
					dlg->SetFolder(folder);
					folder->Release();
				}
			}
			if (kind != FOLDER && !path.empty() && path[0])
			{
				std::string name(path.c_str());
				size_t slash = name.find_last_of("\\/");
				if (slash != std::string::npos)
					name.erase(0, slash + 1);
				dlg->SetFileName(Wide(name.c_str()).c_str());
			}

			IShellItem *item = NULL;
			if (SUCCEEDED(dlg->Show(owner)) && SUCCEEDED(dlg->GetResult(&item)))
			{
				PWSTR wide = NULL;
				if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &wide)))
				{
					char out[MAX_PATH * 2] = "";
					if (WideCharToMultiByte(CP_ACP, 0, wide, -1, out, sizeof(out), NULL, NULL))
					{
						path = out;
						chosen = true;
					}
					CoTaskMemFree(wide);
				}
				item->Release();
			}
			dlg->Release();
		}
		if (SUCCEEDED(com))
			CoUninitialize();
		return chosen;
	}
}
