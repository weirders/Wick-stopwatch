// A single HTTP request on its own connection, for the few calls to Hermes that do not go over the WebSocket.
#pragma once
#include <functional>
#include <string>

#include "link.h"

// headers: complete lines, each ending in \r\n. body writes exactly bodySize bytes.
// Returns the status code, or 0 when there was no complete answer.
int httpRequest(const Endpoint& e, const std::string& method, const std::string& path, const std::string& headers, size_t bodySize,
                const std::function<bool(Link&)>& body, std::string& answer, int timeoutMs);
