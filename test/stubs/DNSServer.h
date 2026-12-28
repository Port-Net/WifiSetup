// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
enum class DNSReplyCode { NoError };
struct DNSServer { void setErrorReplyCode(DNSReplyCode) {} void start(int, const char*, IPAddress) {} void stop() {} void processNextRequest() {} };
