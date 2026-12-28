#!/bin/bash
# SPDX-FileCopyrightText: 2026 Christian Port
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Tests on a PC. Needs g++, mbedTLS 3.6 or newer (libmbedtls-dev) and python3-cryptography.
# Without installed headers: CXXFLAGS=-I<include dir> LIBCRYPTO=<path to libmbedcrypto.so> test/run.sh
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf $T' EXIT
O="-std=c++17 -Wall -Wextra -fsanitize=address,undefined $CXXFLAGS"; L=${LIBCRYPTO:--lmbedcrypto}
g++ $O transfer_device.cpp ../src/wifi_transfer.cpp -o $T/device $L &
g++ $O -Istubs test_trial.cpp ../src/wifi_setup.cpp ../src/wifi_transfer.cpp -o $T/trial $L; wait %1
python3 test_transfer.py $T/device
$T/trial
