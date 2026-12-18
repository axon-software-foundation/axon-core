#pragma once
#include "../interfaces/interfaces.hpp"

namespace axon {
AxonValue http_parse_json_bounded(const std::string& body,size_t max_values);
// A separate public HTTP module; does not change the specialized Ollama client.
AxonValue http_module_call(const std::string& name, const std::vector<AxonValue>& args,
                          std::shared_ptr<const ExecutionControl> control);
}
