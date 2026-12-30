"""Hardware checklist of WP-26: the device shows colors and effects on its built-in lamps and checks
supply, output and memory; a person says whether they look right."""

from sound_check import run_suite


def run_leds(link, skip_manual=False):
    run_suite(link, "leds", "seen", "has no lamps", "look at both sides", skip_manual)
