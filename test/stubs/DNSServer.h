// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
enum class DNSReplyCode { NoError };
struct DNSServer { static inline std::string name, address; void setErrorReplyCode(DNSReplyCode) {} void start(int, const char* n, IPAddress ip) { name = n; address = ip.toString(); } void stop() {} void processNextRequest() {} };
