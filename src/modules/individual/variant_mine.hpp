#pragma once
// ============================================================================
// ВАРИАНТ 6
// Входные параметры (JSON) и ограничения варианта:
//   capital_expense       (double) — капитальные затраты           >= 1000.0
//   implementation_cost   (double) — стоимость внедрения и обучения >= 0.0
//   monthly_savings       (double) — ежемесячное сокращение издержек > 0.0
//   operating_cost        (double) — ежемесячная стоимость техподдержки
//                                    >= 0.0 и monthly_savings >= operating_cost * 1.1
//   target_period_months  (int)    — горизонт планирования, мес.   [3; 120]
//
// Формулы:
//   total_investment       = capital_expense + implementation_cost
//   payback_period_months  = total_investment / (monthly_savings - operating_cost)
//   roi_percentage         = (((monthly_savings - operating_cost) * target_period_months
//                              - total_investment) / total_investment) * 100.0
//
// Выходные параметры (JSON, округление до 0.01):
//   payback_period_months — срок окупаемости, мес.
//   roi_percentage        — ROI за горизонт планирования, %
// ============================================================================

#include <string>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../../json.hpp"

namespace TaskVariant {

    // Константы модуля.
    inline constexpr double MIN_CAPEX       = 1000.0;  // минимум капитальных затрат
    inline constexpr double OPEX_RATIO      = 1.1;     // monthly_savings >= operating_cost * 1.1
    inline constexpr int    MIN_PERIOD      = 3;       // горизонт, мес.
    inline constexpr int    MAX_PERIOD      = 120;

    // Структура входных данных
    // Поле parse_error заполняет parse(), если тело нельзя разобрать (нет поля, значение не число, битый JSON)
    struct Input {
        double      capital_expense      = 0.0;  // капитальные затраты
        double      implementation_cost  = 0.0;  // внедрение и обучение
        double      monthly_savings      = 0.0;  // экономия в месяц
        double      operating_cost       = 0.0;  // техподдержка в месяц
        int         target_period_months = 0;    // горизонт планирования, мес.
        std::string parse_error;                 // "" — разбор успешен
    };

    // Структура выходных данных
    struct Output {
        double payback_period_months = 0.0;  // срок окупаемости, мес.
        double roi_percentage        = 0.0;  // ROI за горизонт, %
    };

    // Основные расчеты по формулам варианта
    // Предполагается, что validate() уже вернул "" (знаменатели > 0)
    inline Output calculate(const Input& in) {
        Output out{};

        // Совокупные вложения
        double total_investment = in.capital_expense + in.implementation_cost;
        // Чистая ежемесячная выгода
        double net_monthly = in.monthly_savings - in.operating_cost;

        // Срок окупаемости = вложения / чистая выгода в месяц
        out.payback_period_months = total_investment / net_monthly;

        // ROI = ((чистая выгода за горизонт - вложения) / вложения) * 100
        out.roi_percentage =
            ((net_monthly * in.target_period_months - total_investment) / total_investment) * 100.0;

        return out;
    }

    // ------------------------------------------------------------------------
    // Проверка входных данных. Возвращает "" если всё ок, иначе — текст ошибки.
    // Все ограничения проверяются ДО расчёта. Условия записаны в виде
    // !(x >= a) — так дополнительно отклоняется NaN.
    // ------------------------------------------------------------------------
    inline std::string validate(const Input& in) {
        // 1. Ошибки разбора JSON (нет поля, не число и т.п.)
        if (!in.parse_error.empty())
            return in.parse_error;

        // 2. Ограничения варианта
        if (!(in.capital_expense >= MIN_CAPEX))
            return "capital_expense must be >= 1000.0";
        if (!(in.implementation_cost >= 0.0))
            return "implementation_cost must be >= 0.0";
        if (!(in.monthly_savings > 0.0))
            return "monthly_savings must be > 0.0";
        if (!(in.operating_cost >= 0.0))
            return "operating_cost must be >= 0.0";

        // monthly_savings >= operating_cost * 1.1.
        // Сравнение с множителем 11/10 и малым относительным допуском: прямое
        // 10 * 1.1 даёт 11.000000000000002 и ошибочно отклонило бы граничный
        // случай monthly_savings = 11, operating_cost = 10.
        if (in.monthly_savings * 10.0 < in.operating_cost * 11.0 * (1.0 - 1e-12))
            return "monthly_savings must be >= operating_cost * 1.1";

        if (!(in.target_period_months >= MIN_PERIOD && in.target_period_months <= MAX_PERIOD))
            return "target_period_months must be in [3, 120]";

        // 3. Технические ограничения (точность и диапазон double)
        if (in.capital_expense > MAX_MONEY)
            return "capital_expense must be <= 1e15";
        if (in.implementation_cost > MAX_MONEY)
            return "implementation_cost must be <= 1e15";
        if (in.monthly_savings > MAX_MONEY)
            return "monthly_savings must be <= 1e15";
        if (in.operating_cost > MAX_MONEY)
            return "operating_cost must be <= 1e15";

        // Сверхмалая экономия даёт срок окупаемости, не помещающийся в double
        // (результат inf нельзя записать в JSON).
        double payback = (in.capital_expense + in.implementation_cost)
                       / (in.monthly_savings - in.operating_cost);
        if (!std::isfinite(payback) || payback > MAX_PAYBACK)
            return "monthly_savings is too small: payback_period_months must be <= 1e15";

        return "";
    }

    // ------------------------------------------------------------------------
    // Разбор JSON-тела запроса.
    //
    // Небольшой строгий разборщик (RFC 8259) только на стандартной библиотеке:
    //  * тело — ровно один JSON-объект, после него только пробелы;
    //  * числа — по грамматике JSON (без "+5", "01", ".5", NaN, Infinity);
    //  * строки, true/false/null, вложенные объекты и массивы допускаются
    //    синтаксически (лишние поля игнорируются), но как значения наших полей
    //    не являются числами;
    //  * повтор ключа — ошибка; глубина вложенности ограничена (защита стека).
    // ------------------------------------------------------------------------
    namespace detail {

        struct Field {
            bool   is_number = false;  // значение — конечное число JSON
            double num       = 0.0;
        };

        class Scanner {
        public:
            explicit Scanner(const std::string& s) : s_(s) {}

            // Возвращает "" или текст ошибки.
            std::string parse_object(std::map<std::string, Field>& fields) {
                ws();
                if (i_ >= s_.size() || s_[i_] != '{')
                    return "request body must be a JSON object";
                if (!object(0, &fields))
                    return err_.empty() ? "invalid JSON syntax" : err_;
                ws();
                if (i_ != s_.size())
                    return "invalid JSON syntax";
                return "";
            }

        private:
            const std::string& s_;
            size_t             i_ = 0;
            std::string        err_;
            static constexpr int MAX_DEPTH = 32;

            bool eof() const { return i_ >= s_.size(); }

            void ws() {   // пробельные символы по RFC 8259
                while (i_ < s_.size() &&
                       (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r'))
                    ++i_;
            }

            static void put_utf8(std::string& o, unsigned cp) {
                if (cp < 0x80) o += (char)cp;
                else if (cp < 0x800) {
                    o += (char)(0xC0 | (cp >> 6));
                    o += (char)(0x80 | (cp & 0x3F));
                } else {
                    o += (char)(0xE0 | (cp >> 12));
                    o += (char)(0x80 | ((cp >> 6) & 0x3F));
                    o += (char)(0x80 | (cp & 0x3F));
                }
            }

            // Строка JSON; out (если не nullptr) получает раскодированное значение.
            bool string_(std::string* out) {
                if (eof() || s_[i_] != '"') return false;
                ++i_;
                while (!eof()) {
                    unsigned char c = (unsigned char)s_[i_];
                    if (c == '"') { ++i_; return true; }
                    if (c < 0x20) return false;               // управляющие запрещены
                    if (c == '\\') {
                        ++i_;
                        if (eof()) return false;
                        char e = s_[i_];
                        switch (e) {
                            case '"': case '\\': case '/': if (out) *out += e;    break;
                            case 'b': if (out) *out += '\b'; break;
                            case 'f': if (out) *out += '\f'; break;
                            case 'n': if (out) *out += '\n'; break;
                            case 'r': if (out) *out += '\r'; break;
                            case 't': if (out) *out += '\t'; break;
                            case 'u': {
                                if (i_ + 4 >= s_.size()) return false;
                                unsigned cp = 0;
                                for (int k = 1; k <= 4; ++k) {
                                    char h = s_[i_ + k];
                                    cp <<= 4;
                                    if (h >= '0' && h <= '9')      cp |= (unsigned)(h - '0');
                                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                                    else return false;
                                }
                                if (out) put_utf8(*out, cp);
                                i_ += 4;
                                break;
                            }
                            default: return false;
                        }
                        ++i_;
                    } else {
                        if (out) *out += (char)c;
                        ++i_;
                    }
                }
                return false;   // нет закрывающей кавычки
            }

            static bool digit(char c) { return c >= '0' && c <= '9'; }

            // Число по грамматике JSON.
            bool number(Field& f) {
                size_t start = i_;
                if (!eof() && s_[i_] == '-') ++i_;
                if (eof() || !digit(s_[i_])) return false;
                if (s_[i_] == '0') ++i_;
                else while (!eof() && digit(s_[i_])) ++i_;
                if (!eof() && s_[i_] == '.') {
                    ++i_;
                    if (eof() || !digit(s_[i_])) return false;
                    while (!eof() && digit(s_[i_])) ++i_;
                }
                if (!eof() && (s_[i_] == 'e' || s_[i_] == 'E')) {
                    ++i_;
                    if (!eof() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
                    if (eof() || !digit(s_[i_])) return false;
                    while (!eof() && digit(s_[i_])) ++i_;
                }
                std::string tok = s_.substr(start, i_ - start);
                double v = std::strtod(tok.c_str(), nullptr);
                // переполнение (1e400) даёт inf — для нас это не число
                f.is_number = std::isfinite(v);
                f.num       = v;
                return true;
            }

            bool literal(const char* word) {
                size_t n = std::char_traits<char>::length(word);
                if (s_.compare(i_, n, word) != 0) return false;
                i_ += n;
                return true;
            }

            bool value(Field& f, int depth) {
                if (depth > MAX_DEPTH || eof()) return false;
                char c = s_[i_];
                f = Field{};
                if (c == '"') return string_(nullptr);
                if (c == '{') return object(depth + 1, nullptr);
                if (c == '[') return array(depth + 1);
                if (c == 't') return literal("true");
                if (c == 'f') return literal("false");
                if (c == 'n') return literal("null");
                if (c == '-' || digit(c)) return number(f);
                return false;
            }

            bool array(int depth) {
                if (depth > MAX_DEPTH) return false;
                ++i_;                               // '['
                ws();
                if (!eof() && s_[i_] == ']') { ++i_; return true; }
                for (;;) {
                    ws();
                    Field dummy;
                    if (!value(dummy, depth)) return false;
                    ws();
                    if (eof()) return false;
                    if (s_[i_] == ',') { ++i_; continue; }
                    if (s_[i_] == ']') { ++i_; return true; }
                    return false;
                }
            }

            // top != nullptr — объект верхнего уровня: запоминаем его поля.
            bool object(int depth, std::map<std::string, Field>* top) {
                if (depth > MAX_DEPTH) return false;
                ++i_;                               // '{'
                ws();
                if (!eof() && s_[i_] == '}') { ++i_; return true; }
                for (;;) {
                    ws();
                    std::string key;
                    if (!string_(&key)) return false;
                    ws();
                    if (eof() || s_[i_] != ':') return false;
                    ++i_;
                    ws();
                    Field f;
                    if (!value(f, depth)) return false;
                    if (top) {
                        if (top->count(key)) { err_ = "duplicate field: " + key; return false; }
                        (*top)[key] = f;
                    }
                    ws();
                    if (eof()) return false;
                    if (s_[i_] == ',') { ++i_; continue; }
                    if (s_[i_] == '}') { ++i_; return true; }
                    return false;
                }
            }
        };
    } // namespace detail

    inline Input parse(const std::string& body) {
        Input in{};

        std::map<std::string, detail::Field> fields;
        std::string e = detail::Scanner(body).parse_object(fields);
        if (!e.empty()) { in.parse_error = e; return in; }

        // Читает одно числовое поле; при первой ошибке запоминает её.
        auto take = [&](const std::string& key, double& dst) -> bool {
            if (!in.parse_error.empty()) return false;
            auto it = fields.find(key);
            if (it == fields.end())  { in.parse_error = "missing field: " + key;     return false; }
            if (!it->second.is_number) { in.parse_error = key + " must be a number"; return false; }
            dst = it->second.num;
            return true;
        };

        take("capital_expense",     in.capital_expense);
        take("implementation_cost", in.implementation_cost);
        take("monthly_savings",     in.monthly_savings);
        take("operating_cost",      in.operating_cost);

        // Целое поле: читаем как число и требуем целое значение (24, 24.0).
        double period = 0.0;
        if (take("target_period_months", period)) {
            if (std::fabs(period) > 1e9)
                in.parse_error = "target_period_months must be in [3, 120]";
            else if (period != std::floor(period))
                in.parse_error = "target_period_months must be an integer";
            else
                in.target_period_months = (int)period;
        }
        return in;
    }

    // ------------------------------------------------------------------------
    // Формирование JSON.
    // ------------------------------------------------------------------------

    // Число с двумя знаками после запятой (без экспоненты, без "-0.00").
    inline std::string fixed2(double v) {
        char buf[400];
        std::snprintf(buf, sizeof(buf), "%.2f", v);
        std::string s(buf);
        if (s == "-0.00") s = "0.00";
        return s;
    }

    // Кратчайшая запись double, которая читается обратно без потерь.
    inline std::string shortest(double v) {
        char buf[64];
        for (int p = 15; p <= 17; ++p) {
            std::snprintf(buf, sizeof(buf), "%.*g", p, v);
            if (std::strtod(buf, nullptr) == v) break;
        }
        return std::string(buf);
    }

    // Ответ сервера.
    inline std::string to_json(const Output& out) {
        JObj o;
        o.raw("payback_period_months", fixed2(out.payback_period_months));
        o.raw("roi_percentage",        fixed2(out.roi_percentage));
        return o.str();
    }

    // Канонический JSON входных данных для таблицы works (историю строим
    // из разобранных значений, а не из «сырого» тела запроса).
    inline std::string input_to_json(const Input& in) {
        JObj o;
        o.raw("capital_expense",      shortest(in.capital_expense));
        o.raw("implementation_cost",  shortest(in.implementation_cost));
        o.raw("monthly_savings",      shortest(in.monthly_savings));
        o.raw("operating_cost",       shortest(in.operating_cost));
        o.int_("target_period_months", in.target_period_months);
        return o.str();
    }

} // namespace TaskVariant
