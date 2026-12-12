/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#ifndef FELUCCA_USB8
#define FELUCCA_USB8 0
#endif
#define UAC_CHANNELS (FELUCCA_USB8 ? 8u : 2u)
#define UAC_WORDS (UAC_CHANNELS / 2u)
#define UAC_CHANNEL_MAP (FELUCCA_USB8 ? 0u : 3u)
