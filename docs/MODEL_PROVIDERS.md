# Agent model attributes and provider protocols

Current source adds native non-streaming text adapters for OpenAI Responses, Anthropic Messages
and Gemini generateContent. Ollama retains its default adapter and gains an explicit HTTP/HTTPS
endpoint option. The public surface remains agent attributes; connection dictionaries are not
required. No SDK, Python package, local model or server is bundled by this feature.
Existing published beta downloads retain their previous scope; VERSION is unchanged.

## Declarative configuration and explicit calls

<!-- axon-check: run -->
```axon
flow Research {debug=false}
agent Analyst {
    provider openai
    model "YOUR_OPENAI_MODEL"
    api_key_env = "OPENAI_API_KEY"
    request_timeout = 60
    connect_timeout = 10
    max_tokens = 1024
    max_response_bytes = 1048576
    task Explain {
        input = __input__
        prompt = ["Explain the supplied verified facts concisely."]
    }
}
main {
    # Defining an agent does not resolve its key or call the cloud.
    print("Model configuration collected; generation is explicit.")
}
```

Select a model available to your own account before invoking `Analyst->Explain(context)`.
The existing `Analyst(context)`, named task `Analyst->Explain(context)` and
`context >> Analyst` invocation forms remain supported. Task output references and independent
parallel calls keep their existing contracts. The CLI registers built-in adapters without contacting
cloud APIs. Registration does not certify service availability, credentials, model access or quota.
The ordinary optional local Ollama diagnostic remains a local probe when debug output is enabled;
`flow { debug=false }` suppresses that startup probe and its messages.

## Attributes

| Attribute | Contract |
| --- | --- |
| `provider` | `ollama`, `openai`, `anthropic`, `gemini`; existing registered custom adapters remain supported. Ollama is still the default. |
| `model` | Bare identifier or quoted model ID. Required explicitly for built-in cloud providers. There is no cloud model default or model enumeration/account probe. |
| `api_key_env` | Name of a credential environment variable, resolved per call. Cloud defaults: `OPENAI_API_KEY`, `ANTHROPIC_API_KEY`, `GEMINI_API_KEY`. An explicit missing reference never falls back to another key. Inline `api_key` is rejected. |
| `base_url` | Optional API base URL; the provider appends its fixed route. Must not contain credentials, a query or fragment. |
| `base_url_env` | Alternative environment-variable name containing the API base URL. Mutually exclusive with `base_url`; resolved per call. |
| `request_timeout` | Positive seconds, 0.001–3600. Deadline for the model call including provider-lock waiting; cannot extend a flow/agent/task/host deadline. HTTP provider calls default to 30 seconds. |
| `connect_timeout` | Positive seconds, 0.001–3600, default 10, capped by the total HTTP deadline. |
| `max_response_bytes` | Integer 1–67108864, default 8388608. Response-body budget, not a total-process memory cap or token limit. A breach fails instead of returning truncated JSON. |
| `ca_file` | Optional trusted CA PEM path for explicit HTTP(S) endpoints. Certificate/hostname/revocation policy remains the existing HTTP transport policy. No insecure TLS switch is added. |
| `max_tokens` | Positive integer output budget, up to 10000000 at the language boundary; default 4096. Actual account/model/server limits may be lower and are enforced remotely. |
| `temperature` | Finite 0–2 when explicitly set. Cloud omission or `null` leaves sampling to the provider/model. Explicit values may be rejected by models that do not support sampling. Ollama retains its 0.7 default and requires a number. |
| `api_version` | Anthropic only; this adapter targets `2026-10-21`, also its default. Other versions fail explicitly until implemented/tested. This version does not accept temperature: omit it or use `null`. |
| `timeout`, `delay` | Existing agent lifetime budget and post-delay; separate from one model request's budget. |

For provider/model declarations, both the existing `provider openai` and the additive
`provider = "openai"` form work, likewise `model`. Duplicate provider/model declarations and duplicate
recognized model attributes fail. Wrong types/ranges fail during collection before main.
`axon check` checks syntax; execute a program to validate configuration collection. API keys and
endpoint environment references resolve only if a task invokes a model.

Hardware attributes `compute`, `num_gpu`, `num_ctx`, `num_thread`, `main_gpu`, `num_batch`, `f16_kv`,
`low_vram` and `gpu_fallback` remain Ollama configuration. Built-in cloud providers reject them rather
than implying control over remote hardware. Sending an Ollama option is not evidence that every
Ollama release honors it; no new GPU recovery mechanism is implemented by this delivery.

The generic agent metadata grammar is retained; this is not a closed schema for every historical
agent property. Recognized model settings are validated; unrelated metadata keeps its prior behavior.

## Routes and mappings

| Provider | Default base URL and appended route | Credentials | Generation mapping |
| --- | --- | --- | --- |
| OpenAI | `https://api.openai.com/v1` + `/responses` | `Authorization: Bearer ...` | `instructions`, message `input`, `max_output_tokens`; `store=false`, `stream=false` |
| Anthropic | `https://api.anthropic.com/v1` + `/messages` | `x-api-key`, `anthropic-version` | Top-level `system`, user/assistant `messages`, `max_tokens`, `stream=false` |
| Gemini | `https://generativelanguage.googleapis.com/v1beta` + `/models/{encoded-model}:generateContent` | `x-goog-api-key`; never a URL key parameter | `systemInstruction`, `contents`, `generationConfig.maxOutputTokens` |
| Explicit Ollama endpoint | Configured base URL + `/api/chat` | Optional `api_key_env` uses Bearer auth | Original ordered messages, `stream=false`, generation/compute `options` |

Set base URLs to API roots, not full completion routes. Model IDs for Gemini are bare IDs, not
`models/...` paths. A custom endpoint must speak the selected protocol. An OpenAI Chat Completions-only
gateway, Azure deployment, Bedrock or Vertex endpoint is not automatically compatible with these APIs.

Task prompts become system instructions; non-null task input becomes user content. System strings
are joined with newlines for cloud protocols, preserving order. With no non-null input, cloud
protocols receive a minimal non-empty user request `Respond.` so prompt-only tasks remain valid.
Ollama retains the original ordered
system messages. The adapter does not search the internet, enable provider tools or send database
contents implicitly. Prepare/select context locally and explicitly pass it to a task.

<!-- axon-check: run -->
```axon
flow Research {debug=false}
agent Claude {
    provider anthropic
    model "YOUR_ANTHROPIC_MODEL"
    api_key_env="ANTHROPIC_API_KEY"
    api_version="2026-10-21"
    max_tokens=1024
    task Explain {input=__input__ prompt=["Use only the supplied facts."]}
}
agent Google {
    provider gemini
    model "YOUR_GEMINI_MODEL"
    api_key_env="GEMINI_API_KEY"
    max_tokens=1024
    task Explain {input=__input__ prompt=["Use only the supplied facts."]}
}
main {print("Two independent provider configurations; no generation requested.")}
```

## Explicit Ollama endpoint

<!-- axon-check: run -->
```axon
flow Local {debug=false}
agent Processor {
    provider ollama
    model llama3.2
    base_url="http://localhost:11434"
    request_timeout=90
    connect_timeout=5
    max_response_bytes=1048576
    compute="cpu"
    num_ctx=4096
    max_tokens=256
    task Analyze {input=__input__ prompt=["Analyze this context."]}
}
main {print("Ollama endpoint configured without opening a model request.")}
```

Without `base_url`/`base_url_env`, the existing localhost Ollama client remains in use.
`request_timeout` also bounds that legacy client. The other new HTTP-specific Ollama options
(`api_key_env`, `ca_file`, explicit connect/body limits) require an explicit endpoint so they cannot
be silently ignored by the legacy socket client. Explicit endpoints use the existing shared libcurl
transport and strict JSON decoder. Ollama itself remains an external service with external model files.

## Text, errors and budgets

Built-in cloud adapters return visible text as an Axon string and use provider-reported token counts
for existing telemetry. Multiple text parts are concatenated in order. Missing usage counts remain
zero/unknown, not estimated. Gemini thought parts are excluded from visible text; reasoning items
from OpenAI are not exposed as answer text. Values outside supported integral usage bounds fail.
These counters are not an invoice: provider caching/thinking/tool accounting can include other fields.

No streaming, multimodal inputs, tool execution, automatic conversation persistence, web search,
batches, embeddings or retraining is implemented by these text adapters. Responses that require tools,
refusals, non-text-only results, blocked/ambiguous Gemini candidates or incomplete cloud generations
fail explicitly instead of returning null or presenting partial output as a complete answer.
Ollama's existing response/finish behavior remains unchanged.

HTTP non-success, malformed JSON, missing text, TLS/network/framing and body-limit failures become
catchable `ProviderError`. Flow/request cancellation remains `TimeoutError`/`CancelledError`.
There are no automatic model retries, endpoint redirects, provider fallback or hidden cross-provider
calls; timeouts may occur after the upstream service has accepted or billed a request. Decide whether
to retry at the application level. A failed call does not alter another agent's credentials or endpoint.

Model transport diagnostics do not echo authorization values, provider response error bodies or
request prompts. A response that echoes the credential is rejected. These protections do not secure
arbitrary application prints, runtime process memory, a compromised endpoint or OS environment access.
HTTPS is mandatory for credential-bearing endpoints outside exact loopback hosts
(`127.0.0.1`, `localhost`, `[::1]`); explicit unauthenticated Ollama endpoints may use HTTP on a local network.

## Acceptance and live use

- `examples/validation/model_providers.axon` requires `tests/run_model_providers.py --axon PATH`.
  Test-only loopback servers validate four actual HTTP protocol paths, request attributes, Unicode,
  chained tasks, all invocation forms, parallel overlap across providers and between two OpenAI
  agents with separate credentials, error/no-replay behavior, source LF/CRLF,
  response budgets, request/parent deadlines and deferred credentials. They do not generate real LLM text.
- `provider.attributes` registers that acceptance in CTest and checks invalid configuration cases.
- `provider.tls` uses ephemeral PKI/CRL fixtures for all three cloud adapters: verified TLS, auth-header
  placement, response/usage decoding, untrusted CA, hostname mismatch and cancellation before sending.
  It does not modify the operating-system trust store.
- `examples/validation/model_providers_live.axon` is optional real generation. It defaults to local
  Ollama/llama3.2; replace model placeholders and choose a cloud provider or `all-remote` when wanted.
  Only selected agents resolve their keys. Cloud calls require your own API access, available model,
  quota, network and billing. Live vendor generation is not established by a protocol fixture.

Protocol references consulted for this implementation:
[OpenAI Responses](https://developers.openai.com/api/reference/resources/responses/methods/create),
[OpenAI quickstart](https://developers.openai.com/api/docs/quickstart),
[Anthropic Messages](https://platform.claude.com/docs/en/api/messages/create),
[Anthropic API versions](https://platform.claude.com/docs/en/api/versioning),
[Gemini generateContent](https://ai.google.dev/api/generate-content).
