/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "Led/LedController.h"

/**
 * Maps a failed PubSubClient connect state to the LED fault it raises.
 *
 * @param state PubSubClient::state() after the failed connect.
 * @return FaultCode::MqttAuthFailure when the broker refused the client as not
 *         authorized, FaultCode::None for every other state.
 */
FaultCode faultCodeForMqttConnectState(int state);
