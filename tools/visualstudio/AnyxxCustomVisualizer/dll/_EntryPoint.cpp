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

HRESULT EvaluateCastedObject(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pRoot = DkmRootVisualizedExpression::TryCast(pVisualizedExpression);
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
  pValueHome = DkmPointerValueHome::TryCast(pVisualizedExpression->ValueHome());
  if (pValueHome == nullptr) return E_NOTIMPL;

  const UINT64 objectAddress = pValueHome->Address();
#ifdef _DEBUG
  TraceVisualizerNumber(L"objectAddress", objectAddress);
#endif

  const bool is64Bit =
	  (pProcess->SystemInformation()->Flags() &
	   DefaultPort::DkmSystemInformationFlags::Is64Bit) != 0;
  const UINT64 pointerSize = is64Bit ? 8 : 4;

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
  constexpr UINT64 vTableScanSize = 1024;
  for (UINT64 offset = 0; offset < vTableScanSize; offset += pointerSize) {
	UINT64 candidateAddress = 0;
	hr = pProcess->ReadMemory(
		vTableAddress + offset, DkmReadMemoryFlags::None,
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

}  // namespace

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::EvaluateVisualizedExpression(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  return EvaluateCastedObject(pVisualizedExpression, ppResultObject);
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::UseDefaultEvaluationBehavior(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Out_ bool* pUseDefaultEvaluationBehavior,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppDefaultEvaluationResult) {
  HRESULT hr = EvaluateCastedObject(pVisualizedExpression,
						 ppDefaultEvaluationResult);
  if (SUCCEEDED(hr)) {
	*pUseDefaultEvaluationBehavior = false;
	return S_OK;
  }

  if (ppDefaultEvaluationResult != nullptr) {
	*ppDefaultEvaluationResult = nullptr;
  }
  *pUseDefaultEvaluationBehavior = true;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetChildren(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ UINT32 InitialRequestSize,
	_In_ Evaluation::DkmInspectionContext* pInspectionContext,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pInitialChildren,
	_Deref_out_ Evaluation::DkmEvaluationResultEnumContext** ppEnumContext) {
  return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetItems(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ Evaluation::DkmEvaluationResultEnumContext* pEnumContext,
	_In_ UINT32 StartIndex,
	_In_ UINT32 Count,
	_Out_ DkmArray<Evaluation::DkmChildVisualizedExpression*>* pItems) {
  return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::SetValueAsString(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_In_ DkmString* pValue,
	_In_ UINT32 Timeout,
	_Deref_out_opt_ DkmString** ppErrorText) {
  return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CAnyxxCustomVisualizerService::GetUnderlyingString(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ DkmString** ppStringValue) {
  return E_NOTIMPL;
}
