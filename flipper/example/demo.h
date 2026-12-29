#pragma once

// A self-contained, no-permission SDK package owned by the example FAP.
static const char demo[] =
    "{\"schemaVersion\":\"1.0.0\",\"manifest\":{"
    "\"schemaVersion\":\"1.0.0\",\"id\":\"io.github.gl0wa.showontv\","
    "\"version\":\"1.0.0\",\"name\":\"Two Dice\","
    "\"description\":\"A native FAP sent this demo. Press OK to roll two dice.\","
    "\"author\":\"FlipperCast\",\"source\":\"https://github.com/gl0wa/flippercast\","
    "\"license\":\"MIT\",\"category\":\"games\","
    "\"artwork\":{\"glyph\":\"2D6\",\"color\":\"#275145\"},"
    "\"entry\":\"main\",\"runtime\":\"^1.0.0\",\"sdk\":\"^1.0.0\","
    "\"boards\":[\"any\"],\"modes\":[\"local\",\"hybrid\"],\"permissions\":[]},"
    "\"main\":{\"type\":\"action\",\"label\":\"Roll\","
    "\"action\":{\"type\":\"roll\",\"sides\":6,\"count\":2}}}";
