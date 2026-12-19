// Imported first by every entry point, before @openuidev/lang-core loads.
//
// 1. lang-core's runtime telemetry is opt-in and stays off; set the documented
//    opt-out flags as well so nothing in this process ever reports.
// 2. @Sort compares strings with String.prototype.localeCompare and no locale,
//    so its order follows the machine's default ICU locale. Pin it to en-US so
//    the corpus is identical on every machine.
process.env.OPENUI_TELEMETRY_DISABLED = "1";
process.env.DO_NOT_TRACK = "1";
delete process.env.OPENUI_RUNTIME_TELEMETRY_ENABLED;

export const COLLATION_LOCALE = "en-US";
const localeCompare = String.prototype.localeCompare;
Object.defineProperty(String.prototype, "localeCompare", {
  value: function (that, locales, options) {
    return localeCompare.call(this, that, locales ?? COLLATION_LOCALE, options);
  },
  writable: true,
  configurable: true,
});

// lang-core logs "[openui] ..." diagnostics with console.warn (for example an inline Query
// in a value position). They are not part of the summary; count them instead of printing.
export const libWarnings = { count: 0 };
const warn = console.warn;
console.warn = (...args) => {
  if (typeof args[0] === "string" && args[0].startsWith("[openui]")) libWarnings.count++;
  else warn(...args);
};
