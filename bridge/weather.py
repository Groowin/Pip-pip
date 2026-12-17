"""Current weather from Open-Meteo (free, no API key), summarized in Kazakh for the prompt."""
from __future__ import annotations

import time

import httpx

# WMO weather interpretation codes -> Kazakh
WMO_KK = {
    0: "ашық аспан", 1: "негізінен ашық", 2: "аздап бұлтты", 3: "бұлтты",
    45: "тұман", 48: "қырау тұман",
    51: "сәл сіркіреген жаңбыр", 53: "сіркіреген жаңбыр", 55: "қатты сіркіреу",
    56: "мұзды сіркіреу", 57: "мұзды сіркіреу",
    61: "аздап жаңбыр", 63: "жаңбыр", 65: "нөсер жаңбыр",
    66: "мұзды жаңбыр", 67: "мұзды жаңбыр",
    71: "аздап қар", 73: "қар", 75: "қалың қар", 77: "қар түйіршіктері",
    80: "жаңбыр жауып-басылып тұр", 81: "жаңбыр жауып тұр", 82: "қатты нөсер",
    85: "қар жауып тұр", 86: "қатты қар",
    95: "найзағай", 96: "бұршақты найзағай", 99: "қатты бұршақты найзағай",
}

_CACHE_S = 20 * 60


class Weather:
    def __init__(self, latitude: float, longitude: float, city: str):
        self.lat, self.lon, self.city = latitude, longitude, city
        self._cached: str | None = None
        self._at = 0.0

    async def summary(self) -> str | None:
        """One Kazakh sentence, or None when Open-Meteo is unreachable."""
        if self._cached and time.time() - self._at < _CACHE_S:
            return self._cached
        params = {
            "latitude": self.lat,
            "longitude": self.lon,
            "current": "temperature_2m,apparent_temperature,weather_code,wind_speed_10m",
            "daily": "temperature_2m_max,temperature_2m_min,precipitation_probability_max",
            "timezone": "auto",
            "forecast_days": 1,
        }
        try:
            async with httpx.AsyncClient(timeout=6) as client:
                r = await client.get("https://api.open-meteo.com/v1/forecast", params=params)
                r.raise_for_status()
                data = r.json()
        except (httpx.HTTPError, ValueError):
            return self._cached
        self._cached = format_weather(self.city, data)
        self._at = time.time()
        return self._cached


def format_weather(city: str, data: dict) -> str:
    cur = data.get("current", {})
    day = data.get("daily", {})
    desc = WMO_KK.get(int(cur.get("weather_code", -1)), "белгісіз ауа райы")
    t = round(cur.get("temperature_2m", 0))
    feels = round(cur.get("apparent_temperature", t))
    wind = round(cur.get("wind_speed_10m", 0))
    parts = [f"{city}: қазір {t}°C (сезілуі {feels}°C), {desc}, жел {wind} км/сағ"]
    try:
        tmax, tmin = round(day["temperature_2m_max"][0]), round(day["temperature_2m_min"][0])
        parts.append(f"бүгін {tmin}…{tmax}°C")
        rain = day.get("precipitation_probability_max", [None])[0]
        if rain is not None:
            parts.append(f"жауын ықтималдығы {rain}%")
    except (KeyError, IndexError, TypeError):
        pass
    return ", ".join(parts) + "."
