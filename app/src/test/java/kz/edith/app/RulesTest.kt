package kz.edith.app

import kz.edith.app.ai.*
import org.junit.Assert.*
import org.junit.Test
import java.time.LocalDateTime

/** What Edith does without the AI, from the words as Google writes them down. Thursday, two in the afternoon. */
class RulesTest {
    private val now = LocalDateTime.of(2026, 12, 31, 14, 0)
    private fun a(vararg t: String) = Rules.answer(t.toList(), now) { "Алматы: −5°." }
    private fun act(t: String) = a(t).action
    private fun edith(want: String, vararg said: String) { for (s in said) assertEquals(s, Action.OnEdith(want), act(s)) }

    @Test fun timers() {
        edith("timer:300", "5 минутқа таймер қой", "Эдит, бес минутқа таймер қойшы", "таймер на 5 минут", "Таймер 5 минут")
        edith("timer:2100", "отыз бес минутқа таймер"); edith("timer:5400", "бір жарым сағатқа таймер қой"); edith("timer:1800", "жарты сағатқа таймер", "таймер полчаса")
        edith("timer:4200", "1 сағат 10 минутқа таймер қой"); edith("timer:600", "Он минутқа таймер қой")
        assertNull(act("таймер қой")); assertNull(act("100 сағатқа таймер қой"))
    }

    @Test fun alarms() {
        edith("alarm:07:00", "сағат жетіде оят", "таңғы 7-де оят", "Мені ертең сағат 7-де оятшы", "разбуди в 7 утра", "будильник на 7:00")
        edith("alarm:07:30", "7:30-да оят", "сағат жеті жарымда оят", "жеті жарымда оят", "сағат 7 30-да оят")
        edith("alarm:20:00", "кешкі сегізге будильник қой"); edith("alarm:00:00", "түнгі 12-де оят")
        assertNull(act("мені оят"))
    }

    @Test fun reminders() {
        fun r(at: String, what: String, said: String) = assertEquals(said, Action.Reminder(at, what), act(said))
        r("2027-01-01T09:00", "Дәрі ішу", "Ертең тоғызда дәрі ішуді еске сал")
        r("2027-01-01T09:00", "Дәрі ішу", "ертең сағат 9-да дәрі ішуді есіме салшы")
        r("2026-12-31T14:20", "Шай", "20 минуттан кейін шай еске сал")
        r("2026-12-31T17:00", "Асқармен кездесу", "бүгін 5-те Асқармен кездесу еске сал")
        r("2027-01-01T08:00", "Жиналыс", "таңғы 8-де жиналыс еске сал")
        r("2027-01-02T18:30", "Спортзал", "бүрсігүні кешкі 6:30-да спортзал еске сал")
        r("2027-01-01T10:00", "Купить хлеб", "напомни завтра в 10 купить хлеб")
        // words and names that only begin like a command stay
        r("2027-01-01T10:00", "Салат жасау", "ертең 10-да салат жасауды еске сал")
        r("2027-01-01T09:00", "Әнуарға хат жазу", "ертең 9-да Әнуарға хат жазуды еске салшы")
        assertNull(act("дәрі ішуді еске сал")); assertTrue(a("дәрі ішуді еске сал").line.contains("Қай кезде"))
    }

    @Test fun callsAndRoutes() {
        fun c(who: String, vararg s: String) { for (t in s) assertEquals(t, Action.Call(who), act(t)) }
        c("Анам", "Анама қоңырау шал", "анама звондашы"); c("Асқар", "Асқарға қоңырау шал", "Эдит Асқарға қоңырау шалшы"); c("Айгүл", "Айгүлге қоңырау соқ"); c("Дана", "Данаға қоңырау шал")
        c("Маме", "позвони маме"); c("Шалқар", "Шалқарға қоңырау шал")
        fun g(to: String, vararg s: String) { for (t in s) assertEquals(t, Action.Route(to), act(t)) }
        g("Арбат", "Арбатқа апар", "Эдит, Арбатқа апаршы", "Арбатқа маршрут аш", "Арбатқа жол көрсет", "Арбатқа қалай барамын"); g("Абай көшесі", "Абай көшесіне маршрут"); g("Астана", "маршрут Астана", "Астанаға апар")
        g("Алматы Мега", "Алматы Мегаға апар"); g("Жолдасбеков көшесі", "Жолдасбеков көшесіне апар"); g("Тараз", "Таразға жол тауып бер"); g("Арбата", "как доехать до Арбата")
        assertNull(act("қоңырау шал")); assertNull(act("маршрут аш"))
        assertEquals(Action.RouteOff, act("маршрутты тоқтат")); assertEquals(Action.Route("Арбат", true), act("Арбатқа жаяу апар")); assertEquals(Action.Route("Арбат", false), act("Арбатқа көлікпен апар"))
        assertEquals(Action.Here("үй"), act("осы жер менің үйім")); assertEquals(Action.Here("жұмыс"), act("бұл жер жұмысым")); g("Үй", "үйге апар")
    }

    /** A question of its own is never taken for an answer to what was talked about before. */
    @Test fun aNewQuestionHasNothingToDoWithTheLast() {
        val last = Turned("дәрі ішуді еске сал", "Қай кезде еске салайын?", 0)
        fun after(t: String, b: Turned = last) = Rules.answer(listOf(t), now, before = b) { "Алматы: −5°." }
        assertEquals(Action.Reminder("2027-01-01T09:00", "Дәрі ішу"), after("ертең тоғызда").action)
        for (q in listOf("Телескопты кім ойлап тапты?", "ауа райы қандай", "сағат неше болды")) assertEquals(q, Rules.answer(listOf(q), now) { "Алматы: −5°." }, after(q))
        val hers = Turned("", "Бүгін көңілің қалай?", 0)
        for (q in listOf("Телескопты кім ойлап тапты?", "сағат неше болды")) assertEquals(q, Rules.answer(listOf(q), now) { "Алматы: −5°." }, after(q, hers))
    }

    @Test fun music() {
        assertEquals(Action.Music("Димаш"), act("Димаш әнін қой")); assertEquals(Action.Music("Қайрат Нұртас"), act("Қайрат Нұртас әнін қосшы"))
        assertEquals(Action.Player("play"), act("музыка қой")); assertEquals(Action.Player("pause"), act("музыканы тоқтат")); assertEquals(Action.Player("next"), act("келесі ән"))
        assertEquals(Action.Music("Imagine Dragons"), act("включи Imagine Dragons"))
        assertEquals(Action.Music("Димаш", true), act("телефоннан Димаш әнін қой"))
    }

    @Test fun plainQuestions() {
        assertEquals("Сағат 14:00.", a("Сағат неше болды?").line); assertEquals("Бүгін 31 желтоқсан, бейсенбі.", a("бүгін қай күн").line)
        assertEquals("Алматы: −5°.", a("Бүгін ауа райы қандай?").line); assertNull(act("рахмет"))
        assertEquals(Action.Search("Қазақстанда қанша облыс бар"), act("Эдит, Қазақстанда қанша облыс бар?"))
        assertEquals(Action.Search("Абай Құнанбаев"), act("Абай Құнанбаев"))
        assertEquals("surprised", a().face); assertNull(act("Эдит"))
        // the second guess of the recogniser is the one that makes sense
        assertEquals(Action.OnEdith("timer:300"), a("5 минутқа тайм мир", "5 минутқа таймер").action)
    }

    @Test fun theOwnersName() {
        val now = java.time.LocalDateTime.of(2026, 12, 31, 14, 0)
        assertEquals("Сенің атың Алмас.", Rules.answer(listOf("Эдит атым кім"), now, "Алмас").line)
        assertEquals("Сенің атың Алмас.", Rules.answer(listOf("менің атым кім"), now, "Алмас").line)
        val ask = Rules.answer(listOf("атым кім"), now)
        assertTrue(ask.more && ask.line.endsWith("Атың кім?"))
        assertEquals(Action.Name("Алмас"), Rules.answer(listOf("менің атым алмас"), now).action)
        assertEquals("Мен Эдитпін, сенің көмекшіңмін.", Rules.answer(listOf("атың кім"), now, "Алмас").line)
    }

    /** "Еске сал" without a time: she asks, and the answer completes it. */
    @Test fun aQuestionBackIsUnderstood() {
        val now = java.time.LocalDateTime.of(2026, 12, 31, 14, 0)
        val ask = Rules.answer(listOf("дәрі ішуді еске сал"), now)
        assertTrue(ask.more && ask.action == null)
        val done = Rules.answer(listOf("ертең тоғызда"), now, "", Turned("дәрі ішуді еске сал", ask.line, 0))
        assertEquals(Action.Reminder("2027-01-01T09:00", "Дәрі ішу"), done.action); assertFalse(done.more)
        val timer = Rules.answer(listOf("он минут"), now, "", Turned("таймер қой", "Неше минутқа қояйын?", 0))
        assertEquals(Action.OnEdith("timer:600"), timer.action)
        // something else instead of an answer
        assertEquals(Action.Player("next"), Rules.answer(listOf("келесі ән"), now, "", Turned("қоңырау шал", "Кімге қоңырау шалайын?", 0)).action)
        assertEquals(Action.Name("Алмас"), Rules.answer(listOf("Алмас"), now, "", Turned("атым кім", "Әлі білмеймін. Атың кім?", 0)).action)
        // she asked how the day was: that is no web search
        assertNull(Rules.answer(listOf("жақсы өтті"), now, "", Turned("", "Күнің қалай өтті?", 0)).action)
    }

    @Test fun edithObeysWithoutAKey() {
        edith("volume:up", "дыбысты көтер", "сделай громче звук"); edith("volume:30", "дыбысты отызға қой")
        edith("brightness:down", "жарықты түсір"); edith("screen:off", "экранды өшір"); edith("light:on", "шамды жақ", "фонарикті қос"); edith("light:off", "шамды өшір")
        edith("theme:1", "ғарыш стилін қос"); edith("open:calendar", "күнтізбені аш"); edith("open:settings", "баптауды көрсет"); edith("messages:clear", "хабарламаларды тазала")
        edith("findphone", "телефонымды тап"); edith("water", "су іштім")
        assertTrue(Rules.isQuestion("телескопты кім ойлап тапты")); assertFalse(Rules.isQuestion("алма нан сүт"))
    }
}
