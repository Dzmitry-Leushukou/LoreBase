import { createContext, useContext, useState, useEffect } from "react";
import type { ReactNode } from "react";
import en from "./locales/en.json";
import ru from "./locales/ru.json";
export type Key = keyof typeof en;
const dictionaries = { en, ru };
const Context = createContext({
  language: "en",
  setLanguage: (_value: string) => {},
  t: (key: string) => key,
});
export function I18n({ children }: { children: ReactNode }) {
  const [language, set] = useState(
    localStorage.getItem("lore.language") === "ru" ? "ru" : "en",
  );
  useEffect(() => {
    document.documentElement.lang = language;
  }, [language]);
  function setLanguage(value: string) {
    set(value);
    localStorage.setItem("lore.language", value);
    document.documentElement.lang = value;
  }
  function t(key: string) {
    return (
      dictionaries[language as "en" | "ru"][key as Key] ||
      en[key as Key] ||
      en.unexpectedError
    );
  }
  return (
    <Context.Provider value={{ language, setLanguage, t }}>
      {children}
    </Context.Provider>
  );
}
export const useI18n = () => useContext(Context);
