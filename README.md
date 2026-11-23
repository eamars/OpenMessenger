# Open Messenger

A pager for AI agents. An agent posts a short message over Wi-Fi; the pager greets it with a hello naming the sender, shows the message, then keeps it in a list you scroll with a knob. Chinese and English.

It is built from parts on hand: the OpenTrickler controller board with a Waveshare ESP32-S3-Pico in its Pico socket, and the mini 12864 display with its knob, wired as on an OpenTrickler.

**Status:** being designed. The proposal is [ADR-001](docs/developments_plans/ADR-001-pager/README.md), with its [mock-ups](docs/developments_plans/ADR-001-pager/mockups/pager_12864.png).

## The hardware

The [technical brief](docs/technical_brief.md) lists the parts, and the pin map from the Pico header to the ESP32-S3's GPIOs.

## Working on the firmware

An ESP-IDF v6.1 project: `idf.py build`, then `idf.py -p <port> flash`. Before changing it, read [AGENTS.md](AGENTS.md).

## License

GPLv3. See [LICENSE](LICENSE). The fonts keep their own licences ([fonts/README.md](fonts/README.md)).
