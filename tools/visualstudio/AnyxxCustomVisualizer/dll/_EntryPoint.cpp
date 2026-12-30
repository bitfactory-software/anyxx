#include "stdafx.h"
#include "_EntryPoint.h"

#include <DbgHelp.h>

#include <mutex>
#include <string>

#pragma comment(lib, "DbgHelp.lib")

namespace {

#ifdef _DEBUG
void TraceVisualizerValue(const wchar_t* label, const wchar_t* value) {
  CString message;
  message.Format(L"AnyxxCustomVisualizer: %ls: %ls\r\n", label, value);
  OutputDebugStringW(message);
}

void TraceVisualizerNumber(const wchar_t* label, unsigned long long value) {
  CString message;
  message.Format(L"AnyxxCustomVisualizer: %ls: 0x%016llx\r\n", label, value);
  OutputDebugStringW(message);
}
#endif

HRESULT EvaluateAsExpression(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_z_ const wchar_t* expression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  HRESULT hr;

  DkmInspectionContext* pParentInspectionContext =
	  pVisualizedExpression->InspectionContext();

  CComPtr<DkmString> pExpression;
  hr = DkmString::Create(DkmSourceString(expression), &pExpression);
  if (FAILED(hr)) return hr;

  CAutoDkmClosePtr<DkmLanguageExpression> pLanguageExpression;
  hr = DkmLanguageExpression::Create(
	  pParentInspectionContext->Language(), DkmEvaluationFlags::TreatAsExpression,
	  pExpression, DkmDataItem::Null(), &pLanguageExpression);
  if (FAILED(hr)) return hr;

  CComPtr<DkmInspectionContext> pInspectionContext;
  hr = DkmInspectionContext::Create(
	  pParentInspectionContext->InspectionSession(),
	  pParentInspectionContext->RuntimeInstance(), pParentInspectionContext->Thread(),
	  pParentInspectionContext->Timeout(),
	  DkmEvaluationFlags::TreatAsExpression | DkmEvaluationFlags::ShowValueRaw,
	  pParentInspectionContext->FuncEvalFlags(), pParentInspectionContext->Radix(),
	  pParentInspectionContext->Language(), pParentInspectionContext->ReturnValue(),
	  (Evaluation::DkmCompiledVisualizationData*)nullptr,
	  Evaluation::DkmCompiledVisualizationDataPriority::None,
	  pParentInspectionContext->ReturnValues(), pParentInspectionContext->SymbolsConnection(),
	  &pInspectionContext);
  if (FAILED(hr)) return hr;

  CComPtr<DkmEvaluationResult> pEEEvaluationResult;
  hr = pVisualizedExpression->EvaluateExpressionCallback(
	  pInspectionContext, pLanguageExpression, pVisualizedExpression->StackFrame(),
	  &pEEEvaluationResult);
  if (FAILED(hr)) return hr;

  *ppResultObject = pEEEvaluationResult.Detach();
  return S_OK;
}

HRESULT EvaluateUnsignedExpression(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_z_ const wchar_t* expression,
	_Out_ UINT64* pValue) {
  CComPtr<DkmEvaluationResult> pResult;
  HRESULT hr = EvaluateAsExpression(pVisualizedExpression, expression, &pResult);
  if (FAILED(hr)) return hr;

  CComPtr<DkmSuccessEvaluationResult> pSuccess =
	  DkmSuccessEvaluationResult::TryCast(pResult);
  if (pSuccess == nullptr || pSuccess->Value() == nullptr) return E_FAIL;

  wchar_t* pEnd = nullptr;
  *pValue = wcstoull(pSuccess->Value()->Value(), &pEnd, 0);
  if (pEnd == pSuccess->Value()->Value()) return E_FAIL;
  return S_OK;
}

HRESULT ReadDecoratedTypeName(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ UINT64 typeInfoAddress,
	_Out_ std::string& decoratedName) {
  DkmProcess* pProcess = pVisualizedExpression->RuntimeInstance()->Process();
  const bool is64Bit =
	  (pProcess->SystemInformation()->Flags() &
	   DefaultPort::DkmSystemInformationFlags::Is64Bit) != 0;
  const UINT64 decoratedNameOffset = is64Bit ? 16 : 8;

  constexpr size_t chunkSize = 64;
  constexpr size_t maxNameSize = 4096;
  char chunk[chunkSize];
  decoratedName.clear();

  for (size_t offset = 0; offset < maxNameSize; offset += chunkSize) {
	HRESULT hr = pProcess->ReadMemory(
		typeInfoAddress + decoratedNameOffset + offset, DkmReadMemoryFlags::None,
		chunk, chunkSize, nullptr);
	if (FAILED(hr)) return hr;

	const auto* pEnd = static_cast<char*>(memchr(chunk, '\0', chunkSize));
	const size_t count = pEnd ? static_cast<size_t>(pEnd - chunk) : chunkSize;
	decoratedName.append(chunk, count);
	if (pEnd != nullptr) return S_OK;
  }

  return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
}

bool UndecorateRttiTypeName(const std::string& rawName,
						std::wstring& typeName) {
  const char* pTypeEncoding = rawName.c_str();
  if (*pTypeEncoding == '.') ++pTypeEncoding;
  if (pTypeEncoding[0] == '?' && pTypeEncoding[1] == 'A') pTypeEncoding += 2;
  if (*pTypeEncoding == '\0') return false;

  constexpr char sentinelName[] = "__anyxx_type";
  std::string syntheticName = "?__anyxx_type@@3";
  syntheticName += pTypeEncoding;
  syntheticName += "A";

  char output[4096];
  DWORD length;
  {
	static std::mutex dbgHelpMutex;
	std::lock_guard<std::mutex> lock(dbgHelpMutex);
	length = UnDecorateSymbolName(syntheticName.c_str(), output,
							  static_cast<DWORD>(_countof(output)),
							  UNDNAME_COMPLETE);
  }
  if (length == 0) return false;

  std::string undecorated(output, length);
  std::string sentinelSuffix = " ";
  sentinelSuffix += sentinelName;
  if (undecorated.size() <= sentinelSuffix.size() ||
	  undecorated.compare(undecorated.size() - sentinelSuffix.size(),
						  sentinelSuffix.size(), sentinelSuffix) != 0) {
	return false;
  }
  undecorated.resize(undecorated.size() - sentinelSuffix.size());

  static const char* classPrefixes[] = {"class ", "struct ", "enum ", "union "};
  for (const char* prefix : classPrefixes) {
    const size_t prefixSize = strlen(prefix);
    if (undecorated.size() >= prefixSize &&
        undecorated.compare(0, prefixSize, prefix) == 0) {
      undecorated.erase(0, prefixSize);
      break;
    }
  }

  typeName.assign(undecorated.begin(), undecorated.end());
  return !typeName.empty();
}

DkmRootVisualizedExpression* GetRootVisualizedExpression(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression) {
  auto* pRoot = DkmRootVisualizedExpression::TryCast(pVisualizedExpression);
  if (pRoot != nullptr) return pRoot;

  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  while (pChild != nullptr) {
	DkmVisualizedExpression* pParent = pChild->Parent();
	pRoot = DkmRootVisualizedExpression::TryCast(pParent);
	if (pRoot != nullptr) return pRoot;
	pChild = DkmChildVisualizedExpression::TryCast(pParent);
  }

  return nullptr;
}

HRESULT EvaluateCastedObject(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pRoot = GetRootVisualizedExpression(pVisualizedExpression);
  if (pRoot == nullptr) return E_NOTIMPL;

  CString rootFullName;
  DkmString* pFullName = pRoot->FullName();
  if (pFullName != nullptr && pFullName->Value() != nullptr) {
	rootFullName = pFullName->Value();
  }
  if (rootFullName.IsEmpty()) return E_NOTIMPL;
#ifdef _DEBUG
  TraceVisualizerValue(L"rootFullName", rootFullName);
#endif

  static const wchar_t* payloadExpressionTemplates[] = {
	  L"(%s).proxy_.ptr_",
	  L"(%s).proxy_.ptr",
	  L"(%s).proxy_._Ptr",
	  L"(%s).proxy_",
  };

  DkmProcess* pProcess = pVisualizedExpression->RuntimeInstance()->Process();
  CComPtr<DkmPointerValueHome> pValueHome;
  pValueHome = DkmPointerValueHome::TryCast(pRoot->ValueHome());
  if (pValueHome == nullptr) return E_NOTIMPL;

  const UINT64 objectAddress = pValueHome->Address();
#ifdef _DEBUG
  TraceVisualizerNumber(L"objectAddress", objectAddress);
#endif

  const bool is64Bit =
	  (pProcess->SystemInformation()->Flags() &
	   DefaultPort::DkmSystemInformationFlags::Is64Bit) != 0;
  const UINT32 pointerSize = is64Bit ? 8u : 4u;

  UINT64 vTableAddress = 0;
  HRESULT hr = pProcess->ReadMemory(
	  objectAddress, DkmReadMemoryFlags::None,
	  &vTableAddress, pointerSize, nullptr);
#ifdef _DEBUG
  TraceVisualizerNumber(L"ReadVTableAddress HRESULT", hr);
  TraceVisualizerNumber(L"vTableAddress", vTableAddress);
#endif
  if (FAILED(hr) || vTableAddress == 0) return E_NOTIMPL;

  UINT64 typeInfoAddress = 0;
  constexpr UINT32 vTableScanSize = 1024u;
  for (UINT32 offset = 0; offset < vTableScanSize; offset += pointerSize) {
	UINT64 candidateAddress = 0;
	hr = pProcess->ReadMemory(
		vTableAddress + static_cast<UINT64>(offset), DkmReadMemoryFlags::None,
		&candidateAddress, pointerSize, nullptr);
	if (FAILED(hr) || candidateAddress == 0) continue;

	std::string candidateName;
	hr = ReadDecoratedTypeName(pVisualizedExpression,
							candidateAddress, candidateName);
	if (FAILED(hr) || candidateName.size() < 5) continue;
	const char* candidateEncoding = candidateName.c_str();
	if (candidateEncoding[0] != '.' || candidateEncoding[1] != '?' ||
		candidateEncoding[2] != 'A' ||
		(candidateEncoding[3] != 'V' && candidateEncoding[3] != 'U')) continue;

	std::wstring candidateTypeName;
	if (!UndecorateRttiTypeName(candidateName, candidateTypeName)) continue;

	typeInfoAddress = candidateAddress;
#ifdef _DEBUG
	TraceVisualizerNumber(L"typeInfoAddress", typeInfoAddress);
	TraceVisualizerValue(L"rawName", CStringW(candidateName.c_str()));
	TraceVisualizerValue(L"typeName", candidateTypeName.c_str());
#endif
	break;
  }

  if (typeInfoAddress == 0) return E_NOTIMPL;


  std::string rawName;
  hr = ReadDecoratedTypeName(pVisualizedExpression, typeInfoAddress, rawName);
#ifdef _DEBUG
  TraceVisualizerNumber(L"ReadDecoratedTypeName HRESULT", hr);
  TraceVisualizerValue(L"rawName", CStringW(rawName.c_str()));
#endif
  if (FAILED(hr)) return hr;

  std::wstring typeName;
  const bool hasTypeName = UndecorateRttiTypeName(rawName, typeName);
#ifdef _DEBUG
  TraceVisualizerValue(L"typeName", typeName.c_str());
#endif
  if (!hasTypeName) return E_NOTIMPL;

  for (const auto* payloadExpressionTemplate : payloadExpressionTemplates) {
	CString payloadExpression;
	payloadExpression.Format(payloadExpressionTemplate, rootFullName.GetString());

	CString expression;
	expression.Format(L"*reinterpret_cast<const %ls*>(%s)", typeName.c_str(),
				  payloadExpression.GetString());

	#ifdef _DEBUG
	  TraceVisualizerValue(L"castExpression", expression);
	#endif
	  CComPtr<DkmEvaluationResult> pResult;
	  hr = EvaluateAsExpression(pVisualizedExpression, expression, &pResult);
	#ifdef _DEBUG
	  TraceVisualizerNumber(L"EvaluateAsExpression HRESULT", hr);
	  TraceVisualizerNumber(
		  L"successResult",
		  DkmSuccessEvaluationResult::TryCast(pResult) != nullptr ? 1 : 0);
	#endif
	  if (SUCCEEDED(hr) &&
		  DkmSuccessEvaluationResult::TryCast(pResult) != nullptr) {
	  *ppResultObject = pResult.Detach();
	  return S_OK;
	}
  }

  return E_NOTIMPL;
}

HRESULT EvaluateRawObject(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pRoot = GetRootVisualizedExpression(pVisualizedExpression);
  if (pRoot == nullptr || pRoot->FullName() == nullptr ||
	  pRoot->FullName()->Value() == nullptr) {
	return E_NOTIMPL;
  }

  CString expression;
  expression.Format(L"(%s)", pRoot->FullName()->Value());
  return EvaluateAsExpression(pVisualizedExpression, expression, ppResultObject);
}

HRESULT EvaluateProxyPointerObject(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pRoot = GetRootVisualizedExpression(pVisualizedExpression);
  if (pRoot == nullptr || pRoot->FullName() == nullptr ||
	  pRoot->FullName()->Value() == nullptr) {
	return E_NOTIMPL;
  }

  static const wchar_t* pointerExpressionTemplates[] = {
	  L"(%s).proxy_.ptr_",
	  L"(%s).proxy_.ptr",
	  L"(%s).proxy_._Ptr",
	  L"(%s).proxy_",
  };

  for (const auto* pointerExpressionTemplate : pointerExpressionTemplates) {
	CString expression;
	expression.Format(pointerExpressionTemplate, pRoot->FullName()->Value());

	CComPtr<DkmEvaluationResult> pResult;
	HRESULT hr = EvaluateAsExpression(pVisualizedExpression, expression, &pResult);
	if (FAILED(hr)) continue;
	if (DkmSuccessEvaluationResult::TryCast(pResult) == nullptr) continue;

	*ppResultObject = pResult.Detach();
	return S_OK;
  }

  return E_NOTIMPL;
}

HRESULT CreateSuccessResultWithDisplay(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ Evaluation::DkmSuccessEvaluationResult* pSource,
	_In_opt_z_ const wchar_t* pName,
	_In_opt_z_ const wchar_t* pValue,
	_Deref_out_ Evaluation::DkmSuccessEvaluationResult** ppResultObject) {
  CComPtr<DkmString> pDisplayName;
  HRESULT hr = DkmString::Create(
	  DkmSourceString(pName != nullptr ? pName : pSource->Name()->Value()),
	  &pDisplayName);
  if (FAILED(hr)) return hr;

  CComPtr<DkmString> pDisplayValue;
  DkmString* pDisplayValueRaw = pSource->Value();
  if (pValue != nullptr) {
	hr = DkmString::Create(DkmSourceString(pValue), &pDisplayValue);
	if (FAILED(hr)) return hr;
	pDisplayValueRaw = pDisplayValue;
  }

  return DkmSuccessEvaluationResult::Create(
	  pVisualizedExpression->InspectionContext(),
	  pVisualizedExpression->StackFrame(), pDisplayName, pSource->FullName(),
	  pSource->Flags(), pDisplayValueRaw, pSource->EditableValue(),
	  pSource->Type(), pSource->Category(), pSource->Access(),
	  pSource->StorageType(), pSource->TypeModifierFlags(), pSource->Address(),
	  pSource->CustomUIVisualizers(), pSource->ExternalModules(),
	  DkmDataItem::Null(), ppResultObject);
}

CString GetShortTypeName(DkmString* pType) {
  if (pType == nullptr || pType->Value() == nullptr) return L"Object";

  CString typeName(pType->Value());
  int namespaceSeparator = typeName.ReverseFind(L':');
  if (namespaceSeparator >= 0) typeName = typeName.Mid(namespaceSeparator + 1);

  typeName.Trim();
  static const wchar_t* qualifiers[] = {
      L"const ", L"volatile ", L"class ", L"struct ", L"enum ", L"union "};
  bool removedQualifier;
  do {
    removedQualifier = false;
    for (const wchar_t* qualifier : qualifiers) {
      size_t qualifierLength = wcslen(qualifier);
      if (typeName.Left(static_cast<int>(qualifierLength)) == qualifier) {
        typeName = typeName.Mid(static_cast<int>(qualifierLength));
        removedQualifier = true;
        break;
      }
    }
  } while (removedQualifier);

  int trailingSpace = typeName.FindOneOf(L" <*");
  if (trailingSpace >= 0) typeName = typeName.Left(trailingSpace);
  return typeName;
}

CString NormalizeRootDisplayName(DkmString* pName) {
  if (pName == nullptr || pName->Value() == nullptr) return L"";

  CString name(pName->Value());
  name.Trim();
  if (name.GetLength() >= 2 && name[0] == L'(' &&
      name[name.GetLength() - 1] == L')') {
    name = name.Mid(1, name.GetLength() - 2);
    name.Trim();
  }

  return name;
}

HRESULT CreateSyntheticChild(
	_In_ Evaluation::DkmVisualizedExpression* pParent,
	_In_ UINT32 index,
	_Deref_out_ Evaluation::DkmChildVisualizedExpression** ppChild) {
  CComPtr<DkmEvaluationResult> pBackingResult;
  HRESULT hr = index == 0
	  ? EvaluateProxyPointerObject(pParent, &pBackingResult)
	  : EvaluateCastedObject(pParent, &pBackingResult);
  if (FAILED(hr)) return hr;

  CComPtr<DkmSuccessEvaluationResult> pSuccess =
	  DkmSuccessEvaluationResult::TryCast(pBackingResult);
  if (pSuccess == nullptr) return E_NOTIMPL;

  CComPtr<DkmSuccessEvaluationResult> pDisplayResult;
  const wchar_t* displayName = index == 0 ? L"proxy ptr" : L"proxy unerased";
  hr = CreateSuccessResultWithDisplay(
	  pParent, pSuccess, displayName, nullptr, &pDisplayResult);
  if (FAILED(hr)) return hr;

  return DkmChildVisualizedExpression::Create(
	  pParent->InspectionContext(), pParent->VisualizerId(), pParent->SourceId(),
	  pParent->StackFrame(), nullptr, pDisplayResult, pParent, index,
	  DkmDataItem::Null(), ppChild);
}

HRESULT CreateSyntheticChildren(
	_In_ Evaluation::DkmVisualizedExpression* pParent,
	_In_ UINT32 startIndex,
	_In_ UINT32 count,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pItems) {
  constexpr UINT32 totalCount = 2;
  if (startIndex >= totalCount || count == 0) {
	pItems->Length = 0;
	pItems->Members = nullptr;
	return S_OK;
  }

  UINT32 returnedCount = totalCount - startIndex;
  if (returnedCount > count) returnedCount = count;

  HRESULT hr = DkmAllocArray(returnedCount, pItems);
  if (FAILED(hr)) return hr;

  for (UINT32 offset = 0; offset < returnedCount; ++offset) {
	hr = CreateSyntheticChild(
		pParent, startIndex + offset, &pItems->Members[offset]);
	if (FAILED(hr)) {
	  DkmFreeArray(*pItems);
	  pItems->Length = 0;
	  pItems->Members = nullptr;
	  return hr;
	}
  }

  return S_OK;
}

HRESULT CreateWrappedChildren(
	_In_ Evaluation::DkmVisualizedExpression* pParent,
	_In_ const DkmArray<Evaluation::DkmEvaluationResult*>& results,
	_In_ UINT32 startIndex,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pItems) {
  HRESULT hr = DkmAllocArray(results.Length, pItems);
  if (FAILED(hr)) return hr;

  for (UINT32 offset = 0; offset < results.Length; ++offset) {
	hr = DkmChildVisualizedExpression::Create(
		pParent->InspectionContext(), pParent->VisualizerId(),
		pParent->SourceId(), pParent->StackFrame(), nullptr,
		results.Members[offset], pParent, startIndex + offset,
		DkmDataItem::Null(), &pItems->Members[offset]);
	if (FAILED(hr)) {
	  DkmFreeArray(*pItems);
	  pItems->Length = 0;
	  pItems->Members = nullptr;
	  return hr;
	}
  }

  return S_OK;
}

bool IsSyntheticChild(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression) {
  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  return pChild != nullptr &&
	 DkmRootVisualizedExpression::TryCast(pChild->Parent()) != nullptr;
}

}  // namespace

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::EvaluateVisualizedExpression(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  if (pChild != nullptr) {
	return pChild->EvaluationResult()->QueryInterface(
		__uuidof(DkmEvaluationResult),
		reinterpret_cast<void**>(ppResultObject));
  }

  CComPtr<DkmEvaluationResult> pRawResult;
  HRESULT hr = EvaluateRawObject(pVisualizedExpression, &pRawResult);
  if (FAILED(hr)) return hr;

  CComPtr<DkmSuccessEvaluationResult> pRawSuccess =
	  DkmSuccessEvaluationResult::TryCast(pRawResult);
  if (pRawSuccess == nullptr) return pRawResult.CopyTo(ppResultObject);

  CComPtr<DkmEvaluationResult> pCastedResult;
  hr = EvaluateCastedObject(pVisualizedExpression, &pCastedResult);
  if (FAILED(hr)) return pRawResult.CopyTo(ppResultObject);

  CComPtr<DkmSuccessEvaluationResult> pCastedSuccess =
	  DkmSuccessEvaluationResult::TryCast(pCastedResult);
  if (pCastedSuccess == nullptr) return pRawResult.CopyTo(ppResultObject);

  CString summaryValue;
  summaryValue.Format(L"anyxx::any{%s%s}",
					  GetShortTypeName(pCastedSuccess->Type()).GetString(),
					  pCastedSuccess->Value() != nullptr
						  ? pCastedSuccess->Value()->Value()
						  : L"{}");

  CString displayName = NormalizeRootDisplayName(pRawSuccess->Name());
  const wchar_t* pDisplayName = displayName.IsEmpty()
							   ? pRawSuccess->Name()->Value()
							   : displayName.GetString();

  CComPtr<DkmSuccessEvaluationResult> pSummary;
  hr = CreateSuccessResultWithDisplay(
	  pVisualizedExpression, pRawSuccess, pDisplayName,
	  summaryValue, &pSummary);
  if (FAILED(hr)) return hr;

  return pSummary->QueryInterface(
	  __uuidof(DkmEvaluationResult),
	  reinterpret_cast<void**>(ppResultObject));
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::UseDefaultEvaluationBehavior(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Out_ bool* pUseDefaultEvaluationBehavior,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppDefaultEvaluationResult) {
  if (ppDefaultEvaluationResult != nullptr) {
	*ppDefaultEvaluationResult = nullptr;
  }

  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  if (pChild != nullptr) {
	*pUseDefaultEvaluationBehavior = true;
	if (ppDefaultEvaluationResult == nullptr) return S_OK;

	if (IsSyntheticChild(pVisualizedExpression)) {
	  CComPtr<DkmEvaluationResult> pSyntheticResult;
	  HRESULT hr = pChild->Index() == 0
		  ? EvaluateProxyPointerObject(pVisualizedExpression, &pSyntheticResult)
		  : EvaluateCastedObject(pVisualizedExpression, &pSyntheticResult);
	  if (FAILED(hr)) return hr;
	  return pSyntheticResult.CopyTo(ppDefaultEvaluationResult);
	}

	return pChild->EvaluationResult()->QueryInterface(
		__uuidof(DkmEvaluationResult),
		reinterpret_cast<void**>(ppDefaultEvaluationResult));
  }

  CComPtr<DkmEvaluationResult> pCastedResult;
  if (FAILED(EvaluateCastedObject(pVisualizedExpression, &pCastedResult))) {
	*pUseDefaultEvaluationBehavior = true;
	if (ppDefaultEvaluationResult != nullptr) {
	  return EvaluateRawObject(pVisualizedExpression, ppDefaultEvaluationResult);
	}
	return S_OK;
  }

  *pUseDefaultEvaluationBehavior = false;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetChildren(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ UINT32 InitialRequestSize,
	_In_ Evaluation::DkmInspectionContext* pInspectionContext,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pInitialChildren,
	_Deref_out_ Evaluation::DkmEvaluationResultEnumContext** ppEnumContext) {
  pInitialChildren->Length = 0;
  pInitialChildren->Members = nullptr;

  if (DkmRootVisualizedExpression::TryCast(pVisualizedExpression) != nullptr) {
	HRESULT hr = CreateSyntheticChildren(
		pVisualizedExpression, 0, InitialRequestSize, pInitialChildren);
	if (FAILED(hr)) return hr;

	return DkmEvaluationResultEnumContext::Create(
		2, pVisualizedExpression->StackFrame(), pInspectionContext,
		DkmDataItem::Null(), ppEnumContext);
  }

  if (!IsSyntheticChild(pVisualizedExpression)) return E_NOTIMPL;

  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  CComPtr<DkmEvaluationResult> pBackingResult;
  HRESULT hr = pChild->Index() == 0
	  ? EvaluateProxyPointerObject(pVisualizedExpression, &pBackingResult)
	  : EvaluateCastedObject(pVisualizedExpression, &pBackingResult);
  if (FAILED(hr)) return hr;

  CAutoDkmArray<DkmEvaluationResult*> backingChildren;
  CComPtr<DkmEvaluationResultEnumContext> pBackingEnumContext;
  hr = pVisualizedExpression->GetChildrenCallback(
	  pBackingResult, InitialRequestSize, pInspectionContext,
	  &backingChildren, &pBackingEnumContext);
  if (FAILED(hr)) return hr;

  hr = CreateWrappedChildren(
	  pVisualizedExpression, backingChildren, 0, pInitialChildren);
  if (FAILED(hr)) return hr;

  *ppEnumContext = pBackingEnumContext.Detach();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetItems(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ Evaluation::DkmEvaluationResultEnumContext* pEnumContext,
	_In_ UINT32 StartIndex,
	_In_ UINT32 Count,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pItems) {
  if (DkmRootVisualizedExpression::TryCast(pVisualizedExpression) != nullptr) {
	return CreateSyntheticChildren(
		pVisualizedExpression, StartIndex, Count, pItems);
  }

  if (!IsSyntheticChild(pVisualizedExpression)) return E_NOTIMPL;

  CAutoDkmArray<DkmEvaluationResult*> backingItems;
  HRESULT hr = pVisualizedExpression->GetItemsCallback(
	  pEnumContext, StartIndex, Count, &backingItems);
  if (FAILED(hr)) return hr;

  return CreateWrappedChildren(
	  pVisualizedExpression, backingItems, StartIndex, pItems);
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::SetValueAsString(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ DkmString* pValue,
	_In_ UINT32 Timeout,
	_Deref_out_opt_ DkmString** ppErrorText) {
  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  CComPtr<DkmEvaluationResult> pDefaultResult;
  HRESULT hr = S_OK;
  if (pChild != nullptr && !IsSyntheticChild(pVisualizedExpression)) {
	pDefaultResult = pChild->EvaluationResult();
  } else if (pChild != nullptr && pChild->Index() == 0) {
	hr = EvaluateProxyPointerObject(pVisualizedExpression, &pDefaultResult);
  } else if (pChild != nullptr && pChild->Index() == 1) {
	hr = EvaluateCastedObject(pVisualizedExpression, &pDefaultResult);
  } else {
	hr = EvaluateRawObject(pVisualizedExpression, &pDefaultResult);
  }
  if (FAILED(hr)) return hr;

  return pVisualizedExpression->SetValueAsStringCallback(
	  pDefaultResult, pValue, Timeout, ppErrorText);
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetUnderlyingString(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ DkmString** ppStringValue) {
  auto* pChild = DkmChildVisualizedExpression::TryCast(pVisualizedExpression);
  CComPtr<DkmEvaluationResult> pDefaultResult;
  HRESULT hr = S_OK;
  if (pChild != nullptr && !IsSyntheticChild(pVisualizedExpression)) {
	pDefaultResult = pChild->EvaluationResult();
  } else if (pChild != nullptr && pChild->Index() == 0) {
	hr = EvaluateProxyPointerObject(pVisualizedExpression, &pDefaultResult);
  } else if (pChild != nullptr && pChild->Index() == 1) {
	hr = EvaluateCastedObject(pVisualizedExpression, &pDefaultResult);
  } else {
	hr = EvaluateRawObject(pVisualizedExpression, &pDefaultResult);
  }
  if (FAILED(hr)) return hr;

  return pVisualizedExpression->GetUnderlyingStringCallback(
	  pDefaultResult, ppStringValue);
}
