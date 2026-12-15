// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.records.no_exceptions:
// the public headers of foundation.records, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8).
#include <utility>
#include <vector>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  Result<RecordValue> text = ReadRecordText(R"({"a":[1.5,true,null,"x"]})");
  if (!text.ok() || !WriteRecordText(*text).ok() ||
      !CloneRecordValue(*text).ok()) {
    return Status(ErrorCode::kInternal, "text");
  }
  Result<RecordValue> number = MakeRecordNumber("1e-400");
  Result<RecordValue> array = MakeRecordArray();
  Result<RecordValue> object = MakeRecordObject();
  Result<RecordValue> string = MakeRecordString("s");
  if (!number.ok() || !array.ok() || !object.ok() || !string.ok() ||
      !number->AsNumberText().ok() || !number->IsInteger().ok() ||
      number->AsDouble().ok() || number->AsInt64().ok() ||
      number->AsUint64().ok() || !string->AsString().ok() ||
      !array->Append(RecordValue::Bool(true)).ok() ||
      !object->Set("k", std::move(*string)).ok() || !object->Find("k").ok() ||
      !object->KeyAt(0).ok() || !array->At(0).ok() || array->size() != 1 ||
      !(*array->At(0))->AsBool().ok() || object->Equals(*array) ||
      object->kind() != RecordKind::kObject) {
    return Status(ErrorCode::kInternal, "value");
  }
  const Result<Json> json = RecordValueToJson(*object);
  if (!json.ok() || !RecordValueFromJson(*json).ok()) {
    return Status(ErrorCode::kInternal, "json");
  }
  const Result<const SchemaRegistry*> schemas = ContractSchemas();
  if (!schemas.ok() ||
      !(*schemas)->Contains("urn:imce:contract:method_card:0.1.0") ||
      !(*schemas)
           ->Validate(*object, "urn:imce:contract:method_card:0.1.0")
           .ok() ||
      !(*schemas)->ValidateDocument(*object).ok()) {
    return Status(ErrorCode::kInternal, "schemas");
  }
  std::vector<RecordValue> mine;
  if (!MakeSchemaRegistry(std::move(mine)).ok() || ContractVersions().empty() ||
      !SchemaDigest(kNewestContractVersion).ok() ||
      ContractName(ContractKind::kRunRecord).empty()) {
    return Status(ErrorCode::kInternal, "contracts");
  }
  std::vector<RecordViolation> violations;
  Result<ContractDocument> document = ReadContractDocument("{}", &violations);
  if (document.ok() ||
      ValidateContractDocument(RecordValue::Null(), &violations).ok()) {
    return Status(ErrorCode::kInternal, "document");
  }
  ContractDocument written;
  if (WriteContractDocument(written).ok()) {
    return Status(ErrorCode::kInternal, "write");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
