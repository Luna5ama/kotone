"""Performance roles for the discrete Aurora instruments.

A note in the octave parts is written at the pitch played by the lead.
The answer and accent parts have their own input. No MIDI is stored here.
"""
from dataclasses import dataclass

# Both the file stem and the display label begin with a searchable part code.
TITLES = (
    "Hanging On", "Remember", "Pushed Down", "Ignite", "Limitless", "Alive",
    "Candyland", "Calling", "Melomania", "Puzzle", "Synergy",
)
ROLE_LABELS = {
    "Lead": "主音",
    "Pluck": "拨音",
    "Low": "低八度",
    "High": "高八度",
    "Accent": "重音",
    "Vowel": "元音应答",
    "Lift": "上挑应答",
}
EXTRA = {
    2: ("Pluck", "Low"),
    3: ("Pluck", "Low"),
    4: ("Pluck", "Low", "Accent"),
    7: ("Pluck", "High"),
    8: ("Pluck", "Vowel"),
    9: ("Pluck", "Low", "High"),
    10: ("Pluck", "High"),
    11: ("Pluck", "Lift"),
}
INDEPENDENT = ("Accent", "Vowel", "Lift")


@dataclass(frozen=True)
class Part:
    song: int
    letter: str
    role: str

    @property
    def code(self):
        return f"{self.song:02d}{self.letter}"

    @property
    def source(self):
        return {"Vowel": 12, "Lift": 13}.get(self.role, self.song)

    @property
    def title(self):
        return TITLES[self.song - 1]

    @property
    def ident(self):
        stem = self.title.lower().replace(" ", "-")
        return f"music.aurora.parts.{stem}.{self.role.lower()}"

    @property
    def stem(self):
        return f"Aurora {self.code} {self.title} {self.role}"

    @property
    def file(self):
        return self.stem + ".kotone"

    @property
    def label(self):
        return f"{self.code}  {self.title} · {ROLE_LABELS[self.role]}"

    @property
    def folder(self):
        return "Plucks" if self.role == "Pluck" else "Leads"

    @property
    def can_stack(self):
        return self.song in EXTRA and self.role not in ("Vowel", "Lift")

    @property
    def independent(self):
        return self.role in INDEPENDENT

    @property
    def oscillators(self):
        """Fixed at compile time. Only full lead timbres can include a double."""
        if self.role == "Lead":
            on = ["core", "unison", "strike", "noise"]
            if "High" not in EXTRA.get(self.song, ()):
                on.append("upper")
            return on
        if self.role in INDEPENDENT:
            return ["core", "unison", "upper", "strike", "noise"]
        return [{"High": "upper", "Low": "lower", "Pluck": "pluck"}[self.role]]


PARTS = tuple(
    Part(number, chr(ord("A") + position), role)
    for number in range(1, len(TITLES) + 1)
    for position, role in enumerate(("Lead", *EXTRA.get(number, ())))
)
BY_CODE = {part.code: part for part in PARTS}
