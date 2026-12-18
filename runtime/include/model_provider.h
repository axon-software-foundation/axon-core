#pragma once
#include "../interfaces/interfaces.hpp"
namespace axon {
// No SDK/runtime dependency: adapters use the existing bounded HTTP transport.
std::shared_ptr<IProviderAdapter> make_remote_model_provider(const std::string& provider);
LLMResponse complete_model_http(const LLMRequest& request);
void validate_model_base_url(const std::string& url, bool credentials);
bool model_environment_name(const std::string& name);
}
