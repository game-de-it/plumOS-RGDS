from pathlib import Path
import random
from tempfile import TemporaryDirectory
import unittest

from liveness import Event, Span, analyze
from visibility_report import (
    ABORT, BEGIN, DONE, END, HEADER, MAGIC, MAY_WRITE, OPAQUE, OVERWRITE, PREDICATE,
    READ, RECORD, START, VBLANK, VRAM_SIZE, VRAM_START, ByteSet, build_report,
)


def record(kind, source=0, offset=0, size=0, data=0):
    address = VRAM_START + offset if size else 0
    return RECORD.pack(kind, source, address, size, data)


def draw(ordinal, *effects):
    return (record(BEGIN, data=ordinal), *effects, record(END, data=ordinal))


def segment(*events, tail=True):
    items = (record(START, data=30), record(VBLANK, data=30), *events)
    trailer = record(DONE, data=len(items)) if tail else b""
    return HEADER.pack(MAGIC, VRAM_START, VRAM_SIZE) + b"".join(items) + trailer


def report(data):
    with TemporaryDirectory() as directory:
        trace = Path(directory) / "capture.vis"
        trace.write_bytes(data)
        return build_report(trace)


class VisibilityTests(unittest.TestCase):
    def test_small_span_eraser_proves_real_draw_can_be_omitted(self):
        result = report(segment(
            *draw(41, record(MAY_WRITE, 3, 30, 20)),
            record(OVERWRITE, 11, 20, 50),
            record(READ, 7, 10, 70),
        ))
        self.assertTrue(result["complete_access_trace"])
        self.assertEqual(result["proven_omittable_draws"], 1)
        self.assertEqual(result["vblank_bounded"]["omittable_draw_overwrite_sources"], {"memory_fill": 1})
        self.assertEqual(result["vblank_bounded"]["omittable_draws_by_vblank"], {30: 1})

    def test_partial_write_cannot_erase_old_edge(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 4094, 7)),
            record(OVERWRITE, 11, 4094, 6),
        ))
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["kept_draw_consumers"], {"segment_end": 1})

    def test_frame_boundary_keeps_old_value_despite_later_kill(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 4094, 7)),
            record(VBLANK, data=31),
            record(OVERWRITE, 11, 4090, 20),
        ))
        self.assertEqual(result["whole_segment"]["proven_omittable_draws"], 1)
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["kept_draw_consumers"], {"vblank_boundary": 1})

    def test_display_read_and_cpu_read_keep_both_consumer_categories(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 8000, 40)),
            record(READ, 7, 8000, 10),
            record(READ, 1, 8035, 5),
            record(OVERWRITE, 11, 8000, 40),
        ))
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["kept_draw_consumers"], {"lcd": 1, "scalar_cpu": 1})

    def test_dropped_draw_does_not_keep_its_texture_producer_live(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 20, 30)),
            *draw(2, record(READ, 5, 20, 30), record(MAY_WRITE, 3, 70, 40)),
            record(OVERWRITE, 11, 20, 100),
        ))
        self.assertEqual(result["proven_omittable_draws"], 2)

    def test_scope_cpu_and_unknown_ops_are_barriers(self):
        for effect in (record(READ, 1, 99, 1), record(OPAQUE, 14)):
            with self.subTest(effect=effect):
                result = report(segment(
                    *draw(1, record(MAY_WRITE, 3, 20, 30)),
                    *draw(2, record(MAY_WRITE, 3, 70, 40), effect),
                    record(OVERWRITE, 11, 20, 100),
                ))
                self.assertEqual(result["proven_omittable_draws"], 0)
                self.assertEqual(result["vblank_bounded"]["draws"]["kept_opaque"], 1)

    def test_external_may_write_is_a_barrier(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 20, 30)),
            record(MAY_WRITE, 9, 70, 40),
            record(OVERWRITE, 11, 20, 100),
        ))
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["kept_draw_consumers"], {"possible_external_display_transfer": 1})

    def test_missing_writes_is_not_automatically_an_omission(self):
        result = report(segment(
            *draw(1, record(MAY_WRITE, 3, 20, 30)),
            *draw(2, record(READ, 5, 70, 40)),
            record(OVERWRITE, 11, 20, 100),
        ))
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["draws"]["kept_no_tracked_write"], 1)

    def test_predicates_count_separately_from_draw_liveness(self):
        result = report(segment(
            *draw(90, record(PREDICATE, 1, data=0)),
            *draw(91, record(PREDICATE, 2, data=52)),
            *draw(92, record(PREDICATE, 2, data=53)),
        ))
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["predicate_candidate_draws"], 3)
        self.assertEqual(result["predicate_candidates_by_reason"], {"no_writable_output": 1, "fully_clipped": 2})
        self.assertEqual(result["runtime_skipped_draw_calls_by_reason"], {"fully_clipped": 2})
        self.assertEqual(result["first_reported_nonzero_runtime_skip_counter"], 52)
        self.assertEqual(result["last_reported_nonzero_runtime_skip_counter"], 53)
        self.assertEqual(result["vblank_bounded"]["draws"]["predicate_without_writes"], 3)

    def test_uninstrumented_scalar_cpu_disqualifies_liveness_certification(self):
        result = report(segment(
            record(OPAQUE, 1),
            *draw(1, record(MAY_WRITE, 3, 20, 30)),
            record(OVERWRITE, 11, 20, 100),
            *draw(2, record(PREDICATE, 1, data=74)),
        ))
        self.assertTrue(result["capture_complete"])
        self.assertFalse(result["complete_access_trace"])
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["whole_segment"]["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["unverified_omittable_draws"], 1)
        self.assertEqual(result["runtime_skipped_draw_calls_by_reason"], {"no_writable_output": 1})

    def test_gpu_cpu_cache_read_and_invalidation_are_recognized(self):
        result = report(segment(
            record(OPAQUE, 22),
            *draw(1, record(MAY_WRITE, 3, 20, 30)),
            record(READ, 20, 30, 4),
            record(OVERWRITE, 11, 20, 100),
            record(MAY_WRITE, 21, 40, 8),
        ))
        self.assertTrue(result["complete_access_trace"])
        self.assertEqual(result["proven_omittable_draws"], 0)
        self.assertEqual(result["vblank_bounded"]["kept_draw_consumers"], {"cpu_cache_download": 1})

    def test_range_inventory_counts_exact_transfer_destinations_and_read_sources(self):
        result = report(segment(
            record(READ, 7, 4094, 2), record(READ, 7, 4096, 5),
            record(READ, 1, 4105, 2), record(OPAQUE, 2),
            record(MAY_WRITE, 9, 4094, 7), record(MAY_WRITE, 9, 4094, 7),
            record(MAY_WRITE, 9, 4101, 4), record(READ, 5, 4098, 1),
            record(READ, 1, 4099, 2),
        ))
        reads = result["physical_read_ranges_by_source"]
        self.assertNotIn("cpu_block", reads)
        self.assertEqual(reads["lcd"], {
            "unique_bytes": 7, "merged_range_count": 1, "ranges_truncated": False,
            "ranges": [{"start": "0x18000ffe", "end_exclusive": "0x18001005", "size_bytes": 7}],
        })
        destinations = result["transfer_destinations_by_source"]["display_transfer"]
        self.assertEqual(destinations["distinct_destination_ranges"], 2)
        self.assertEqual(destinations["writes"], 3)
        active, unused = destinations["destinations"]
        self.assertEqual(active["writes"], 2)
        self.assertEqual(active["overlapping_read_events"], 4)
        self.assertEqual(active["overlapping_reads_by_source"], {"lcd": 2, "texture": 1, "scalar_cpu": 1})
        self.assertEqual(unused["overlapping_read_events"], 0)

    def test_range_inventory_reports_full_counts_when_output_is_truncated(self):
        result = report(segment(*(
            event
            for offset in range(0, 80, 2)
            for event in (record(READ, 1, offset, 1), record(MAY_WRITE, 10, offset, 1))
        )))
        reads = result["physical_read_ranges_by_source"]["scalar_cpu"]
        self.assertTrue(reads["ranges_truncated"])
        self.assertEqual(reads["unique_bytes"], 40)
        self.assertEqual(reads["merged_range_count"], 40)
        self.assertEqual(len(reads["ranges"]), 32)
        transfers = result["transfer_destinations_by_source"]["texture_copy"]
        self.assertTrue(transfers["ranges_truncated"])
        self.assertEqual(transfers["writes"], 40)
        self.assertEqual(transfers["distinct_destination_ranges"], 40)
        self.assertEqual(len(transfers["destinations"]), 32)

    def test_out_of_filter_draw_write_makes_draw_opaque(self):
        result = report(segment(
            *draw(5, record(MAY_WRITE, 3, VRAM_SIZE-2, 4)),
            record(OVERWRITE, 11, VRAM_SIZE-2, 2),
        ))
        self.assertEqual(result["vblank_bounded"]["draws"]["kept_opaque"], 1)
        self.assertEqual(result["proven_omittable_draws"], 0)

    def test_invalid_files_never_certify_a_drop(self):
        valid = segment(*draw(4, record(MAY_WRITE, 3, 0, 50)), record(OVERWRITE, 11, 0, 50))
        cases = (valid[:-1], valid[:-RECORD.size], valid[:-RECORD.size]+record(DONE, data=914),
                 segment(*draw(1, record(MAY_WRITE, 3, 20, 30)), record(ABORT)),
                 segment(record(BEGIN, data=1), record(END, data=2)), segment(record(VBLANK, data=32)),
                 segment(record(PREDICATE, 1, data=0)), segment(record(READ, 99, 80, 1)))
        for raw in cases:
            with self.subTest(raw=raw[-RECORD.size:].hex()):
                result = report(raw)
                self.assertFalse(result["complete_access_trace"])
                self.assertEqual(result["proven_omittable_draws"], 0)

    def test_exact_byte_set_handles_full_and_partial_pages(self):
        rng = random.Random(1)
        state = ByteSet(8192)
        naive = [False] * 8192
        for _ in range(500):
            start = rng.randrange(8192)
            stop = rng.randrange(start+1, 8193)
            if rng.randrange(2):
                state.add(start, stop)
                naive[start:stop] = [True] * (stop-start)
            else:
                state.remove(start, stop)
                naive[start:stop] = [False] * (stop-start)
            a = rng.randrange(8192)
            b = rng.randrange(a+1, 8193)
            self.assertEqual(state.intersects(a, b), any(naive[a:b]))
        actual = [False] * 8192
        for start, stop in state.ranges():
            actual[start:stop] = [True] * (stop-start)
        self.assertEqual(actual, naive)
        self.assertEqual(state.totals(), (sum(naive), len(list(state.ranges()))))

    def test_binary_and_reference_agree_for_valid_non_opaque_operations(self):
        generator = random.Random(12)
        for _ in range(8):
            tape, as_events = [], []
            ordinal = 0
            for _ in range(70):
                start = generator.randrange(VRAM_SIZE-400)
                span = Span(start, start + generator.randrange(1, 400))
                if generator.randrange(3) == 0:
                    tape.append(record(OVERWRITE, 11, span.start, span.end-span.start))
                    as_events.append(Event("fill", writes=(span,), overwrites=(span,), required=True))
                else:
                    ordinal += 1
                    tape.extend(draw(ordinal, record(MAY_WRITE, 3, span.start, span.end-span.start)))
                    as_events.append(Event("draw", writes=(span,)))
            wanted = sum(not decision.keep and event.name == "draw"
                         for event, decision in zip(as_events, analyze(as_events, (Span(0, VRAM_SIZE),))))
            self.assertEqual(report(segment(*tape))["proven_omittable_draws"], wanted)


if __name__ == "__main__":
    unittest.main()
