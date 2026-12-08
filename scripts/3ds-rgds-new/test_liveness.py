from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from liveness import ADDRESS_END, Event, Span, TRACE_EVENT, TRACE_MAGIC, analyze, pica_audit, plan_json


def decision_bits(events, state, live_out=None):
    return tuple(decision.keep for decision in analyze(events, state, live_out))


class LivenessTests(unittest.TestCase):
    def test_shared_top_lower_buffer_preserves_the_lower_read(self):
        # One PICA scratch target is first copied to the top LCD. The next
        # draw overwrites its left part, while the lower transfer reads its
        # trailing bytes. Drop both dead top-only draw and transfer after
        # proving a later write replaces the LCD's unpresented version.
        shared, left, tail = Span(0, 100), Span(0, 64), Span(64, 100)
        top, lower = Span(100, 164), Span(164, 200)
        events = [
            Event("earlier tail draw", writes=(tail,), overwrites=(tail,)),
            Event("dead top draw", writes=(left,), overwrites=(left,)),
            Event("unpresented top transfer", reads=(left,), writes=(top,), overwrites=(top,)),
            Event("keep later top draw", writes=(left,), overwrites=(left,)),
            Event("presented top transfer", reads=(left,), writes=(top,), overwrites=(top,)),
            Event("lower transfer", reads=(tail,), writes=(lower,), overwrites=(lower,)),
            Event("physical panels", reads=(top, lower), required=True),
        ]
        self.assertEqual(decision_bits(events, (shared, top, lower), ()),
                         (True, False, False, True, True, True, True))

    def test_partial_or_masked_write_does_not_kill_untouched_bytes(self):
        image, clipped = Span(0, 100), Span(0, 80)
        events = [
            Event("earlier full draw", writes=(image,), overwrites=(image,)),
            Event("clipped draw", writes=(image,), overwrites=(clipped,)),
        ]
        self.assertEqual(decision_bits(events, (image,)), (True, True))
        self.assertEqual(decision_bits(events, (image,), (clipped,)), (False, True))

    def test_blending_consumes_prior_color(self):
        image = Span(0, 100)
        events = [
            Event("background", writes=(image,), overwrites=(image,)),
            Event("blend", reads=(image,), writes=(image,)),
        ]
        self.assertEqual(decision_bits(events, (image,)), (True, True))

    def test_explicit_cpu_read_keeps_old_version_even_after_overwrite(self):
        image = Span(0, 100)
        events = [
            Event("draw requested by guest", writes=(image,), overwrites=(image,)),
            Event("guest memory read", reads=(Span(99, 100),), required=True),
            Event("later clear", writes=(image,), overwrites=(image,)),
        ]
        self.assertEqual(decision_bits(events, (image,), ()), (True, True, False))
        self.assertEqual(decision_bits(events, (image,)), (True, True, True))

    def test_unknown_access_conservatively_observes_all_state(self):
        image = Span(0, 100)
        events = [
            Event("before unmodeled access", writes=(image,), overwrites=(image,)),
            Event("unknown DMA or CPU access", opaque=True),
            Event("after unmodeled access", writes=(image,), overwrites=(image,)),
        ]
        self.assertEqual(decision_bits(events, (image,), ()), (True, True, False))

    def test_adjacent_ranges_are_not_considered_overlapping(self):
        a, b = Span(0, 50), Span(50, 100)
        self.assertEqual(decision_bits([Event("only touches A", writes=(a,))], (a, b), (b,)),
                         (False,))

    def test_state_bounds_and_complete_overwrite_must_be_valid(self):
        for limits in ((-1, 1), (1, 1), (2, 1), (0, ADDRESS_END + 1), (False, 100)):
            with self.subTest(limits=limits), self.assertRaises(ValueError):
                Span(*limits)
        with self.assertRaisesRegex(ValueError, "state bounds"):
            analyze([Event("crosses a hole", reads=(Span(0, 20),), required=True)],
                    (Span(0, 9), Span(10, 20)))
        with self.assertRaisesRegex(ValueError, "state bounds"):
            analyze([], (Span(0, 20),), (Span(0, 21),))
        with self.assertRaisesRegex(ValueError, "overwrite"):
            analyze([Event("unproven outside write", writes=(Span(0, 19),),
                           overwrites=(Span(0, 20),))], (Span(0, 20),))

    def test_source_is_live_when_a_copy_writes_the_final_screen(self):
        src, dst = Span(0, 100), Span(100, 200)
        events = [
            Event("draw", writes=(src,), overwrites=(src,)),
            Event("copy", reads=(src,), writes=(dst,), overwrites=(dst,)),
            Event("completed LCD", reads=(dst,), required=True),
        ]
        self.assertEqual(decision_bits(events, (src, dst), ()), (True, True, True))

    def test_interrupts_are_kept_even_when_the_draw_is_dead(self):
        area = Span(0, 100)
        events = [Event("unconsumed draw", writes=(area,), overwrites=(area,)),
                  Event("GPU completion interrupt", required=True)]
        self.assertEqual(decision_bits(events, (area,), ()), (False, True))


class AuditTests(unittest.TestCase):
    def test_json_trace_requires_explicit_access_coverage(self):
        with TemporaryDirectory() as temp:
            path = Path(temp) / "one.json"
            path.write_text('{"state": [[0, 100]], "events": [{"name": "unknown"}]}')
            with self.assertRaisesRegex(ValueError, "complete access trace"):
                plan_json(path)
            path.write_text('{"complete_access_trace": true, "state": [[0, 100]], '
                            '"events": [{"name": "unknown", "opaque": true}]}')
            self.assertEqual(plan_json(path)["kept"], 1)

    def test_archived_tape_never_claims_safe_drops(self):
        raw = (TRACE_MAGIC + TRACE_EVENT.pack(1, 1, 0, 0, 0) +
               TRACE_EVENT.pack(2, 1, 0, 0, 4) + bytes(4) +
               TRACE_EVENT.pack(7, 1, 0, 0, 0))
        with TemporaryDirectory() as temp:
            path = Path(temp) / "one.pica"
            path.write_bytes(raw)
            result = pica_audit(path)
            self.assertEqual(result["frames"], 1)
            self.assertEqual(result["proven_drops"], 0)
            self.assertFalse(result["complete_access_trace"])

            path.write_bytes(raw[:-1])
            with self.assertRaisesRegex(ValueError, "truncated"):
                pica_audit(path)


if __name__ == "__main__":
    unittest.main()
