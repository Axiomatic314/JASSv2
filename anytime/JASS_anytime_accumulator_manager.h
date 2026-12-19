/*
	JASS_ANYTIME_ACCUMULATOR_MANAGER.H
	----------------------------------
	Copyright (c) 2025 Andrew Trotman
	Released under the 2-clause BSD license (See:https://en.wikipedia.org/wiki/BSD_licenses)
*/
/*!
	@file
	@brief Facrory class for accumulator management strategies
	@author Andrew Trotman
	@copyright 2025 Andrew Trotman
*/
#pragma once

#include <string>

#include "query_heap.h"
#include "query_simple.h"
#include "query_simple_heap.h"
#include "query_simple_simd.h"
#include "accumulator_2d.h"
#include "query_chunk_max.h"
#include "compress_integer.h"
#include "accumulator_simple.h"
#include "query_freq.h"
#include "query_freq_simd.h"
#include "query_chunk_freq.h"
#include "query_chunk_freq_simd.h"

namespace JASS_anytime_accumulator_manager
	{
	/*
		GET_BY_NAME()
		-------------
	*/
	/*!
		@brief Return an accumulator manager given its name, which will normally come from the command line parameter parsing
		@param name [in] The name of the manager to use
		@param codex [in] The decompressor that the manager should use
		@return An accumulator manager
	*/
	JASS::query *get_by_name(const std::string &name, JASS::compress_integer &codex)
		{
		std::cout << "ACCUMULATOR MANAGER:" << name << "\n";

		if (name == "2d_heap")
			return new JASS::query_heap<JASS::accumulator_2d<JASS::query::ACCUMULATOR_TYPE, JASS::query::MAX_DOCUMENTS>>(codex);
		else if (name == "1d_heap")
			return new JASS::query_heap<JASS::accumulator_simple<JASS::query::ACCUMULATOR_TYPE, JASS::query::MAX_DOCUMENTS>>(codex);
		else if (name == "simple")
			return new JASS::query_simple(codex);
		else if (name == "simple_heap")
			return new JASS::query_simple_heap(codex);
#if defined(__AVX512F__)
		else if (name == "simple_simd")
		    return new JASS::query_simple_simd(codex);
#endif
		else if (name == "chunkmax")
			return new JASS::query_chunk_max(codex);
		else if (name == "freq")
			return new JASS::query_freq(codex);
#if defined(__AVX512F__)
		else if (name == "freq_simd")
		    return new JASS::query_freq_simd(codex);
#endif
		else if (name == "chunk_freq")
			return new JASS::query_chunk_freq(codex);
#if defined(__AVX512F__)
		else if (name == "chunk_freq_simd")
		    return new JASS::query_chunk_freq_simd(codex);
#endif
		else if (name.size() > 4 && name.substr(name.size() - 4) == "simd")
			{
			std::cout << "ACCUMULATOR MANAGER IS UNKNOWN! USING 1d_heap\n";
			return new JASS::query_heap<JASS::accumulator_simple<JASS::query::ACCUMULATOR_TYPE, JASS::query::MAX_DOCUMENTS>>(codex);
			}
		else
			{
			std::cout << "ACCUMULATOR MANAGER IS UNKNOWN! USING 1d_heap\n";
			return new JASS::query_heap<JASS::accumulator_simple<JASS::query::ACCUMULATOR_TYPE, JASS::query::MAX_DOCUMENTS>>(codex);
			}
		}
	}
