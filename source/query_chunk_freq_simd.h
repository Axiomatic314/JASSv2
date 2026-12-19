/*
	QUERY_CHUNK_FREQ_SIMD.H
	-----------------------
	Copyright (c) 2026 Andrew Trotman
	Released under the 2-clause BSD license (See:https://en.wikipedia.org/wiki/BSD_licenses)
*/
/*!
	@file
	@brief Everything necessary to process a query using the chunk-max approach of IOQP combined with the histogram approach from query_freq, and AVX-512 to scan the accumulators
	@details see J. Mackenzie, M. Petri, L. Gallagher (2022), IOQP: A simple Impact-Ordered Query Processor written in Rust, Proceedings of DESIRES 2022, pp 22-34.
	(https://github.com/jmmackenzie/ioqp)
	@author Andrew Trotman, Katelyn Harlan
	@copyright 2026 Andrew Trotman
*/
#pragma once
#if defined(__AVX512F__)

#include <cstdint>
#include <immintrin.h>

#include "query_chunk_freq.h"

namespace JASS
	{
	/*
		CLASS QUERY_CHUNK_FREQ_SIMD
		---------------------------
	*/
	/*!
		@brief Everything necessary to process a query is encapsulated in an object of this type
		@details Inherits from query_chunk_freq, replacing sort() with a version that uses AVX-512 to
		scan the chunk_max array and then the accumulators in the chunks that might contain a top-k result.
		It also keeps its own hand-inlined add_rsv() and decode_with_writer(), which update the accumulator,
		chunk_max, and score_freq directly rather than going through accumulator_chunk_max::add().
	*/
	class query_chunk_freq_simd : public query_chunk_freq
		{
		public:
			/*
				QUERY_CHUNK_FREQ_SIMD::QUERY_CHUNK_FREQ_SIMD()
				----------------------------------------------
			*/
			/*!
				@brief Constructor
			*/
			query_chunk_freq_simd(compress_integer &codex) :
				query_chunk_freq(codex)
				{
				/* Nothing */
				}

			/*
				QUERY_CHUNK_FREQ_SIMD::~QUERY_CHUNK_FREQ_SIMD()
				-----------------------------------------------
			*/
			/*!
				@brief Destructor
			*/
			virtual ~query_chunk_freq_simd()
				{
				/* Nothing */
				}

			/*
				QUERY_CHUNK_FREQ_SIMD::SORT()
				-----------------------------
			*/
			/*!
				@brief sort this results list before iteration over it.
				@details  In chunk_max processing, we scan the chunk_max scores looking for instances
				where the score is greater than the bottom of the heap. If we find one then its necessary
				to scan that chunk looking for instances where an accumulator is greater than the bottom
				of the heap.  The heap is then built from those accumulators bu pushing pointers to the
				accumulators onto the heap.  Then we sort the heap.
			*/
			virtual void sort(void)
				{
				if (!sorted)
					{
					sorted = true;
					if (score_freq[0] == documents)
						return;  // all documents scored 0

					//find the top-k lower bound and the positions of the contenders
					ACCUMULATOR_TYPE top_k_lower_bound = 1;
					ACCUMULATOR_TYPE **score_positions[MAX_RSV + 1];
					size_t top_k_contenders = 0;

					ACCUMULATOR_TYPE **where = top_results;
					for (ACCUMULATOR_TYPE current_score = MAX_RSV; current_score > 0; current_score--)
						if (score_freq[current_score] > 0)
							{
							score_positions[current_score] = where;
							where += score_freq[current_score];
							if ((top_k_contenders += score_freq[current_score]) >= top_k)
								{
								top_k_lower_bound = current_score;
								break;
								}
							}

					top_k_contenders = (top_k_contenders < top_k) ? top_k_contenders : top_k;
					needed_for_top_k = top_k - top_k_contenders;

					/*
						Here we scan the chunk looking for values that need to be inserted into the top-k heap.  If a
						chunk max score is less than the bottom of the heap we can skip the chunk, thus avoiding a full scan
					*/
					__m512i lower_bound = _mm512_set1_epi8(top_k_lower_bound - 1);
					__m512i *end_chunk = (__m512i *)((uint8_t *)accumulators.chunk_max + accumulators.number_of_chunks);
					for (__m512i *which_chunk = (__m512i *)accumulators.chunk_max; which_chunk < end_chunk; which_chunk++)
						{
						uint64_t chunk_position;
						for(__mmask64 chunk_ticket = _mm512_cmpgt_epu8_mask(*which_chunk, lower_bound); chunk_ticket != 0; chunk_ticket ^= (uint64_t)1 << chunk_position)
							{
							chunk_position = _tzcnt_u64(chunk_ticket);

							size_t current_chunk = (uint8_t *)which_chunk - accumulators.chunk_max + chunk_position;
							ACCUMULATOR_TYPE *start_accumulator = accumulators.accumulator + (current_chunk * accumulators.width);
							ACCUMULATOR_TYPE *end_accumulator = start_accumulator + accumulators.width;

							__m512i *end = (__m512i *)end_accumulator;
							for (__m512i *batch = (__m512i *)start_accumulator; batch < end; batch++)
								{
								uint64_t position;
							    for (__mmask64 ticket = _mm512_cmpgt_epu8_mask(*batch, lower_bound); ticket != 0; ticket ^= (uint64_t)1 << position)
									{
							        position = _tzcnt_u64(ticket);

									ACCUMULATOR_TYPE *current_accumulator = (ACCUMULATOR_TYPE *)batch + position;
							        *score_positions[*current_accumulator]++ = current_accumulator;
									if (--top_k_contenders <= 0)
										return;
									if (score_positions[*current_accumulator] > top_results + top_k - 1)
										{
										__mmask64 prev_ticket = ticket;
										lower_bound = _mm512_set1_epi8(top_k_lower_bound);
										ticket = _mm512_cmpgt_epu8_mask(*batch, lower_bound) & prev_ticket;
										ticket ^= (uint64_t)1 << position;
										}
						         	}
								}
							}
						}
					}
				}

			/*
				QUERY_CHUNK_FREQ_SIMD::DECODE_WITH_WRITER()
				-------------------------------------------
			*/
			/*!
				@brief Given the integer decoder, the number of integes to decode, and the compressed sequence, decompress (but do not process).
				@param integers [in] The number of integers that are compressed.
				@param compressed [in] The compressed sequence.
				@param compressed_size [in] The length of the compressed sequence.
			*/
			virtual void decode_with_writer(size_t integers, const void *compressed, size_t compressed_size)
				{
				DOCID_TYPE *buffer = reinterpret_cast<DOCID_TYPE *>(decompress_buffer.data());
				codex.decode(buffer, integers, compressed, compressed_size);

				/*
					D1-decode inplace with SIMD instructions then process one at a time
				*/
				simd::cumulative_sum_256(buffer, integers);

				/*
					Process the d1-decoded postings list.  We ask the compiler to unroll the loop as it
					appears to be as fast as manually unrolling it.
				*/
				ACCUMULATOR_TYPE *accumulators_array = accumulators.accumulator;
				ACCUMULATOR_TYPE *chunk_max_array =  accumulators.chunk_max;
				const DOCID_TYPE *end = buffer + integers;
#if defined(__clang__)
				#pragma unroll 8
#elif defined(__GNUC__) || defined(__GNUG__)
				#pragma GCC unroll 8
#endif
				for (DOCID_TYPE *current = buffer; current < end; current++)
					{
					DOCID_TYPE document_id = *current;
					ACCUMULATOR_TYPE *acc = accumulators_array + document_id;
					ACCUMULATOR_TYPE *bm = chunk_max_array + accumulators.which_chunk(document_id);

					score_freq[*acc]--;
					*acc += impact;
					score_freq[*acc]++;
					*bm = (*acc > *bm) ? *acc : *bm;
					}
				}

			/*
				QUERY_CHUNK_FREQ_SIMD::UNITTEST()
				---------------------------------
			*/
			/*!
				@brief Unit test this class
			*/
			static void unittest(void)
				{
				std::vector<std::string> keys = {"one", "two", "three", "four"};
				compress_integer_variable_byte codex;
				query_chunk_freq_simd *query_object = new query_chunk_freq_simd(codex);
				query_object->init(keys, 1024, 2);
				std::ostringstream string;

				/*
					Check the rsv stuff
				*/
				query_object->add_rsv(2, 10);
				query_object->add_rsv(3, 20);
				query_object->add_rsv(2, 2);
				query_object->add_rsv(1, 1);
				query_object->add_rsv(1, 14);

				for (docid_rsv_pair *rsv = query_object->get_first(); rsv != NULL; rsv = query_object->get_next())
					string << "<" << rsv->document_id << "," << (uint32_t)rsv->rsv << ">";
				JASS_assert(string.str() == "<3,20><1,15>");

				/*
					Check the parser
				*/
				size_t times = 0;
				query_object->parse(std::string("one two three"));
				for (const auto &term : query_object->terms())
					{
					times++;
					if (times == 1)
						JASS_assert(term.token() == "one");
					else if (times == 2)
						JASS_assert(term.token() == "two");
					else if (times == 3)
						JASS_assert(term.token() == "three");
					}

				puts("query_chunk_freq_simd::PASSED");
				}
		};
	}
#endif
