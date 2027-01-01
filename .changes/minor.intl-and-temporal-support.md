Added built-in `Temporal` and `Intl` (ECMA-402) support backed by embedded IANA `tzdata2026f` time zones (598 zones, 343 canonical with POSIX tail rules), 13 algorithmic calendars, and Unicode CLDR `46.0.0` / UCD & UCA `16.0.0` data across 40 locales with BCP 47 fallback, requiring zero runtime filesystem access and locking 6,779 passing Test262 files with 0 expected failures across 30 suites.

`Temporal` includes `Now`, `Instant`, `Duration`, `PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, `ZonedDateTime`, and `Date.prototype.toTemporalInstant()`, defaulting workers to `"UTC"` and reading Jam's coarsened wall clock. `Intl` includes `Locale` (with Locale Info methods), `PluralRules`, `Collator`, `Segmenter`, `RelativeTimeFormat`, `ListFormat`, `DisplayNames`, `NumberFormat`, `DateTimeFormat`, `DurationFormat`, `getCanonicalLocales()`, `supportedValuesOf()`, and `.toLocale*` / `.localeCompare()` prototype bridges. Lunisolar calendar tables (`chinese`, `dangi`) and optional external locale packs remain deferred.

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const tz = url.searchParams.get("tz") ?? "America/New_York";
    const locale = url.searchParams.get("locale") ?? "en-US";
    const local = Temporal.Now.instant().toZonedDateTimeISO(tz);
    const amount = new Intl.NumberFormat(locale, {
      style: "currency",
      currency: "USD",
    }).format(1234.5);
    return Response.json({
      local: local.toLocaleString(locale, { dateStyle: "medium", timeStyle: "short" }),
      amount,
    });
  },
};
```
