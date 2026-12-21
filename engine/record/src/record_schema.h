// SPDX-License-Identifier: Apache-2.0
// The JSON Schema (2020-12, in the profile of foundation.records) of a record
// of engine.record, version 0.1.0: the structure, the names of every
// enumeration and the range of every integer that record.h describes.
// CheckRecord() validates a record against it with a SchemaRegistry.
#ifndef IMCE_ENGINE_RECORD_SRC_RECORD_SCHEMA_H_
#define IMCE_ENGINE_RECORD_SRC_RECORD_SCHEMA_H_

#include <string_view>

namespace imce::internal_engine_record_schema {

// The `$id` of the schema.
inline constexpr std::string_view kRecordSchemaId =
    "urn:imce:engine:record:0.1.0";

// The schema text.
inline constexpr std::string_view kRecordSchema = R"json(
{
 "$schema": "https://json-schema.org/draft/2020-12/schema",
 "$id": "urn:imce:engine:record:0.1.0",
 "title": "IMCE engine.record record 0.1.0",
 "description": "A record of engine.record (engine/record/include/imce/engine/record/record.h).",
 "type": "object",
 "additionalProperties": false,
 "required": [
  "format",
  "version",
  "id",
  "provenance",
  "cards",
  "request",
  "refusal",
  "run",
  "run_record",
  "run_record_gap"
 ],
 "properties": {
  "format": {"const": "imce.engine.record"},
  "version": {"const": "0.1.0"},
  "id": {"type": "string", "pattern": "^[A-Za-z0-9][A-Za-z0-9._\\-]{0,127}$"},
  "provenance": {
   "type": "object",
   "additionalProperties": false,
   "required": ["engine_version", "commit"],
   "properties": {
    "engine_version": {"type": "string", "minLength": 1},
    "commit": {"type": "string", "pattern": "^[0-9a-f]{40}$"}
   }
  },
  "cards": {"type": "array", "items": {"type": "string"}},
  "request": {
   "type": "object",
   "additionalProperties": false,
   "required": ["mode", "model", "devices", "targets", "sample_times", "budget"],
   "properties": {
    "mode": {"enum": ["normal", "benchmark"]},
    "model": {
     "type": "object",
     "additionalProperties": false,
     "required": ["epsilon", "initial_value", "start", "end"],
     "properties": {
      "epsilon": {"type": "number"},
      "initial_value": {"type": "number"},
      "start": {"type": "number"},
      "end": {"type": "number"}
     }
    },
    "devices": {"type": "array", "items": {"type": "string"}},
    "targets": {
     "type": "array",
     "items": {
      "type": "object",
      "additionalProperties": false,
      "required": ["qoi", "tolerance"],
      "properties": {
       "qoi": {"enum": ["endpoint", "sampled_max"]},
       "tolerance": {"type": "number"}
      }
     }
    },
    "sample_times": {"type": "array", "items": {"type": "number"}},
    "budget": {
     "type": "object",
     "additionalProperties": false,
     "required": ["wall_time_seconds", "memory_bytes"],
     "properties": {
      "wall_time_seconds": {"type": "number"},
      "memory_bytes": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
     }
    }
   }
  },
  "refusal": {
   "anyOf": [
    {"type": "null"},
    {
     "type": "object",
     "additionalProperties": false,
     "required": ["code", "message"],
     "properties": {"code": {"const": "invalid-argument"}, "message": {"type": "string"}}
    }
   ]
  },
  "run": {
   "anyOf": [
    {"type": "null"},
    {
     "type": "object",
     "additionalProperties": false,
     "required": [
      "selection",
      "attempts",
      "retry",
      "retry_predicted_time_ns",
      "first_verdict",
      "events",
      "state",
      "outcome",
      "reason",
      "evidence",
      "qoi_verdicts",
      "charges"
     ],
     "properties": {
      "selection": {
       "anyOf": [
        {"type": "null"},
        {
         "type": "object",
         "additionalProperties": false,
         "required": ["filter", "candidates", "chosen", "weights", "weights_source"],
         "properties": {
          "filter": {
           "type": "array",
           "items": {
            "type": "object",
            "additionalProperties": false,
            "required": ["card", "reason", "explanation", "first_applicable_steps"],
            "properties": {
             "card": {"type": "string"},
             "reason": {
              "enum": [
               "none",
               "model",
               "device",
               "no_target_evidence",
               "no_applicable_estimator"
              ]
             },
             "explanation": {"type": "string"},
             "first_applicable_steps": {
              "anyOf": [
               {"type": "null"},
               {
                "type": "integer",
                "minimum": 0,
                "maximum": 18446744073709551615
               }
              ]
             }
            }
           }
          },
          "candidates": {
           "type": "array",
           "items": {
            "type": "object",
            "additionalProperties": false,
            "required": [
             "card",
             "card_index",
             "estimator",
             "coarse_steps",
             "step_over_scale",
             "regime",
             "predicted_estimates",
             "predicted_work",
             "weighted_work",
             "exclusion"
            ],
            "properties": {
             "card": {"type": "string"},
             "card_index": {
              "type": "integer",
              "minimum": 0,
              "maximum": 18446744073709551615
             },
             "estimator": {"type": "string"},
             "coarse_steps": {
              "type": "integer",
              "minimum": 0,
              "maximum": 18446744073709551615
             },
             "step_over_scale": {"type": "number"},
             "regime": {
              "type": "integer",
              "minimum": 0,
              "maximum": 18446744073709551615
             },
             "predicted_estimates": {"type": "array", "items": {"type": "number"}},
             "predicted_work": {"$ref": "#/$defs/ode_work"},
             "weighted_work": {"type": "number"},
             "exclusion": {
              "enum": [
               "none",
               "not_applicable",
               "unstable",
               "outside_calibration",
               "predicted_miss"
              ]
             }
            }
           }
          },
          "chosen": {
           "anyOf": [
            {"type": "null"},
            {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
           ]
          },
          "weights": {
           "type": "object",
           "additionalProperties": false,
           "required": ["rhs_evaluations", "jacobian_evaluations", "linear_solves"],
           "properties": {
            "rhs_evaluations": {"type": "number"},
            "jacobian_evaluations": {"type": "number"},
            "linear_solves": {"type": "number"}
           }
          },
          "weights_source": {"type": "string"}
         }
        }
       ]
      },
      "attempts": {
       "type": "array",
       "maxItems": 2,
       "items": {
        "type": "object",
        "additionalProperties": false,
        "required": [
         "candidate",
         "card",
         "coarse_steps",
         "coarse_work",
         "fine_work",
         "weighted_work",
         "time_work",
         "observe_work",
         "estimate_work",
         "estimates",
         "solve_status",
         "endpoint",
         "samples",
         "time_ns"
        ],
        "properties": {
         "candidate": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
         "card": {"type": "string"},
         "coarse_steps": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
         "coarse_work": {"anyOf": [{"type": "null"}, {"$ref": "#/$defs/ode_work"}]},
         "fine_work": {"anyOf": [{"type": "null"}, {"$ref": "#/$defs/ode_work"}]},
         "weighted_work": {"type": "number"},
         "time_work": {"$ref": "#/$defs/time_work"},
         "observe_work": {"$ref": "#/$defs/observe_work"},
         "estimate_work": {"$ref": "#/$defs/estimate_work"},
         "estimates": {
          "type": "array",
          "items": {
           "type": "object",
           "additionalProperties": false,
           "required": ["reason", "estimate", "difference"],
           "properties": {
            "reason": {
             "enum": [
              "none",
              "not_assessed",
              "no_order",
              "coarse_unstable",
              "fine_unstable",
              "non_finite_observation",
              "non_finite_estimate"
             ]
            },
            "estimate": {"anyOf": [{"type": "null"}, {"type": "number"}]},
            "difference": {"anyOf": [{"type": "null"}, {"type": "number"}]}
           }
          }
         },
         "solve_status": {"$ref": "#/$defs/status"},
         "endpoint": {"anyOf": [{"type": "null"}, {"type": "number"}]},
         "samples": {"type": "array", "items": {"type": "number"}},
         "time_ns": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807}
        }
       }
      },
      "retry": {"enum": ["not_needed", "scheduled", "no_candidate", "over_budget"]},
      "retry_predicted_time_ns": {
       "anyOf": [
        {"type": "null"},
        {"type": "integer", "minimum": 0, "maximum": 9223372036854775807}
       ]
      },
      "first_verdict": {"anyOf": [{"type": "null"}, {"$ref": "#/$defs/verdict"}]},
      "events": {
       "type": "array",
       "items": {
        "type": "object",
        "additionalProperties": false,
        "required": [
         "sequence",
         "kind",
         "attempt",
         "elapsed_ns",
         "steps",
         "state",
         "outcome",
         "reason"
        ],
        "properties": {
         "sequence": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
         "kind": {
          "enum": [
           "request_started",
           "selected",
           "attempt_started",
           "solved",
           "estimated",
           "retry_scheduled",
           "stopped",
           "assessed"
          ]
         },
         "attempt": {"type": "integer", "minimum": 0, "maximum": 4294967295},
         "elapsed_ns": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
         "steps": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
         "state": {"$ref": "#/$defs/state"},
         "outcome": {"$ref": "#/$defs/outcome"},
         "reason": {"$ref": "#/$defs/reason"}
        }
       }
      },
      "state": {"$ref": "#/$defs/state"},
      "outcome": {"$ref": "#/$defs/outcome"},
      "reason": {"$ref": "#/$defs/reason"},
      "evidence": {
       "type": "array",
       "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["tolerance", "evidence_class", "applicable", "estimate"],
        "properties": {
         "tolerance": {"type": "number"},
         "evidence_class": {
          "enum": [
           "Prediction",
           "Indicator",
           "Posterior estimate",
           "Certified bound",
           "Reference error"
          ]
         },
         "applicable": {"type": "boolean"},
         "estimate": {"anyOf": [{"type": "null"}, {"type": "number"}]}
        }
       }
      },
      "qoi_verdicts": {
       "type": "array",
       "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["finding", "met"],
        "properties": {
         "finding": {
          "enum": [
           "met_by_estimate",
           "met_by_bound",
           "met_by_reference",
           "estimate_exceeds",
           "bound_exceeds",
           "error_exceeds",
           "not_applicable",
           "cannot_establish",
           "not_assessed"
          ]
         },
         "met": {"type": ["boolean", "null"]}
        }
       }
      },
      "charges": {
       "type": "object",
       "additionalProperties": false,
       "required": [
        "phase_time_ns",
        "wall_time_ns",
        "time_work",
        "observe_work",
        "solve_work",
        "estimate_work",
        "weighted_work",
        "peak_memory_bytes"
       ],
       "properties": {
        "phase_time_ns": {
         "type": "object",
         "additionalProperties": false,
         "required": ["selection", "estimation", "solve", "control", "assessment"],
         "properties": {
          "selection": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
          "estimation": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
          "solve": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
          "control": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
          "assessment": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807}
         }
        },
        "wall_time_ns": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
        "time_work": {"$ref": "#/$defs/time_work"},
        "observe_work": {"$ref": "#/$defs/observe_work"},
        "solve_work": {"$ref": "#/$defs/ode_work"},
        "estimate_work": {"$ref": "#/$defs/estimate_work"},
        "weighted_work": {"type": "number"},
        "peak_memory_bytes": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
       }
      }
     }
    }
   ]
  },
  "run_record": {"type": ["object", "null"]},
  "run_record_gap": {"anyOf": [{"type": "null"}, {"type": "string", "minLength": 1}]}
 },
 "$defs": {
  "state": {
   "enum": [
    "completed",
    "infeasible",
    "stopped_by_budget",
    "cancelled",
    "invalid_request",
    "solver_failure",
    "internal_error"
   ]
  },
  "outcome": {
   "enum": [
    "target_met",
    "target_missed",
    "budget_exceeded",
    "infeasible",
    "assessment_unavailable",
    "failed"
   ]
  },
  "reason": {
   "enum": [
    "none",
    "cancelled",
    "invalid_request",
    "solver_failure",
    "internal_error"
   ]
  },
  "ode_work": {
   "type": "object",
   "additionalProperties": false,
   "required": [
    "steps",
    "rhs_evaluations",
    "jacobian_evaluations",
    "nonlinear_solves",
    "newton_iterations",
    "linear_solves"
   ],
   "properties": {
    "steps": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "rhs_evaluations": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "jacobian_evaluations": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "nonlinear_solves": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "newton_iterations": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "linear_solves": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
   }
  },
  "time_work": {
   "type": "object",
   "additionalProperties": false,
   "required": [
    "rhs_evaluations",
    "jacobian_evaluations",
    "steps",
    "rejected_steps",
    "failed_steps",
    "algebra"
   ],
   "properties": {
    "rhs_evaluations": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
    "jacobian_evaluations": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
    "steps": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
    "rejected_steps": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
    "failed_steps": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
    "algebra": {
     "type": "object",
     "additionalProperties": false,
     "required": [
      "residual_evaluations",
      "jacobian_evaluations",
      "linear_solves",
      "linear_unknowns",
      "newton_iterations",
      "nonlinear_solves",
      "failed_nonlinear_solves"
     ],
     "properties": {
      "residual_evaluations": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "jacobian_evaluations": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "linear_solves": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "linear_unknowns": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "newton_iterations": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "nonlinear_solves": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807},
      "failed_nonlinear_solves": {"type": "integer", "minimum": 0, "maximum": 9223372036854775807}
     }
    }
   }
  },
  "observe_work": {
   "type": "object",
   "additionalProperties": false,
   "required": ["values_read", "samples", "calls", "failed_calls"],
   "properties": {
    "values_read": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "samples": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "calls": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "failed_calls": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
   }
  },
  "estimate_work": {
   "type": "object",
   "additionalProperties": false,
   "required": ["observations", "observed_values", "assessments", "unavailable"],
   "properties": {
    "observations": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "observed_values": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "assessments": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "unavailable": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
   }
  },
  "status": {
   "type": "object",
   "additionalProperties": false,
   "required": ["code", "message"],
   "properties": {
    "code": {
     "enum": [
      "ok",
      "invalid-argument",
      "shape",
      "index",
      "overflow",
      "invalid-state",
      "allocation",
      "memory-access",
      "memory-transfer",
      "unsupported",
      "unavailable",
      "provider",
      "numerical",
      "configuration",
      "io",
      "end-of-file",
      "encoding",
      "version",
      "internal"
     ]
    },
    "message": {"type": "string"}
   }
  },
  "verdict": {
   "type": "object",
   "additionalProperties": false,
   "required": ["outcome", "reason"],
   "properties": {
    "outcome": {"$ref": "#/$defs/outcome"},
    "reason": {"$ref": "#/$defs/reason"}
   }
  }
 }
}
)json";

}  // namespace imce::internal_engine_record_schema

#endif  // IMCE_ENGINE_RECORD_SRC_RECORD_SCHEMA_H_
