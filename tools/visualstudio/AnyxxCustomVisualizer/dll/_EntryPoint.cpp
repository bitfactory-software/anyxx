#include "stdafx.h"
#include "_EntryPoint.h"

#include <DbgHelp.h>

#include <mutex>
#include <string>

#pragma comment(lib, "DbgHelp.lib")

namespace {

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
  typeName.assign(undecorated.begin(), undecorated.end());
  return !typeName.empty();
}

HRESULT EvaluateCastedObject(
	_In_ Evaluation::DkmVisualizedExpression* pVisualizedExpression,
	_Deref_out_opt_ Evaluation::DkmEvaluationResult** ppResultObject) {
  auto* pRoot = DkmRootVisualizedExpression::TryCast(pVisualizedExpression);
  if (pRoot == nullptr) return E_NOTIMPL;

  static const wchar_t* payloadExpressionTemplates[] = {
	  L"(%s).proxy_.ptr_",
	  L"(%s).proxy_.ptr",
	  L"(%s).proxy_._Ptr",
	  L"(%s).proxy_",
  };

  static const wchar_t* typeExpressionTemplates[] = {
	  L"decltype(*(%s).v_table_)::deduced_type",
	  L"decltype(*(%s).v_table_)::concrete_type",
  };

  for (const auto* typeExpressionTemplate : typeExpressionTemplates) {
	CString typeExpression;
	typeExpression.Format(typeExpressionTemplate, pRoot->FullName()->Value());

	for (const auto* payloadExpressionTemplate : payloadExpressionTemplates) {
	  CString payloadExpression;
	  payloadExpression.Format(payloadExpressionTemplate,
					   pRoot->FullName()->Value());

	  CString expression;
	  expression.Format(L"*reinterpret_cast<const %s*>(%s)",
					typeExpression.GetString(),
					payloadExpression.GetString());

	  CComPtr<DkmEvaluationResult> pResult;
	  HRESULT hr =
		  EvaluateAsExpression(pVisualizedExpression, expression, &pResult);
	  if (SUCCEEDED(hr) &&
		  DkmSuccessEvaluationResult::TryCast(pResult) != nullptr) {
		*ppResultObject = pResult.Detach();
		return S_OK;
	  }
	}
  }

  CString typeInfoExpression;
  typeInfoExpression.Format(
	  L"(unsigned long long)((%s).v_table_->type_info_)",
	  pRoot->FullName()->Value());

  UINT64 typeInfoAddress = 0;
  HRESULT hr = EvaluateUnsignedExpression(pVisualizedExpression,
						typeInfoExpression, &typeInfoAddress);
  if (FAILED(hr) || typeInfoAddress == 0) return E_NOTIMPL;

  std::string rawName;
  hr = ReadDecoratedTypeName(pVisualizedExpression, typeInfoAddress, rawName);
  if (FAILED(hr)) return hr;

  std::wstring typeName;
  if (!UndecorateRttiTypeName(rawName, typeName)) return E_NOTIMPL;

  for (const auto* payloadExpressionTemplate : payloadExpressionTemplates) {
	CString payloadExpression;
	payloadExpression.Format(payloadExpressionTemplate, pRoot->FullName()->Value());

	CString expression;
	expression.Format(L"*reinterpret_cast<const %ls*>(%s)", typeName.c_str(),
				  payloadExpression.GetString());

	CComPtr<DkmEvaluationResult> pResult;
	hr = EvaluateAsExpression(pVisualizedExpression, expression, &pResult);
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
