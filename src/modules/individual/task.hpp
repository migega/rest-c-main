#pragma once
// ============================================================================
// МОДУЛЬ INDIVIDUAL: каркас роута.
// Не содержит математики — только вызовы функций варианта.
//
// Эндпоинты модуля:
//   POST /api/v1.1/works/calc-individual         — расчёт (токен обязателен)
//   GET  /api/v1.1/works/history-individual      — история расчётов варианта
//   GET  /api/v1.1/admin/run-tests-individual    — 20 автотестов (admin/owner)
// ============================================================================

#include <string>
#include <vector>
#include <cmath>
#include <utility>
#include "../../lib/httplib.h"
#include "../../database.hpp"
#include "../../json.hpp"
#include "../../routes/auth.hpp"

// ────────────────────────────────────────────────────────────────────────────
// ПОДКЛЮЧИТЕ СВОЙ ВАРИАНТ ЗДЕСЬ (замените одну строку).
// ────────────────────────────────────────────────────────────────────────────
// #include "variant_roi.hpp"
#include "variant_mine.hpp"

namespace Individual {
    using namespace std;
    using namespace httplib;

    // [FIX #8] Метка, по которой записи этого варианта отличаются от записей
    // демо-модуля статистики в общей таблице works (раньше history-individual
    // возвращал и расчёты демо-модуля).
    inline const char* VARIANT_MARK = "%\"capital_expense\"%";

    // ────────────────────────────────────────────────────────────────────────
    // Блок автотестов модуля (20 проверок).
    // Каждая проверка — группа, название и результат (true = пройдено).
    // ────────────────────────────────────────────────────────────────────────
    struct TestCase { string group, name; bool ok; };

    inline vector<TestCase> run_variant_tests() {
        using namespace TaskVariant;
        auto near = [](double a, double b) { return fabs(a - b) < 1e-6; };

        // Тело запроса из пяти значений (значение подставляется как есть).
        auto body = [](const string& capex, const string& impl, const string& sav,
                       const string& opex,  const string& months) {
            return "{\"capital_expense\":" + capex +
                   ",\"implementation_cost\":" + impl +
                   ",\"monthly_savings\":" + sav +
                   ",\"operating_cost\":" + opex +
                   ",\"target_period_months\":" + months + "}";
        };
        // Тело без одного из полей.
        auto without = [](const string& skip) {
            const vector<pair<string,string>> f = {
                {"capital_expense", "8000.0"}, {"implementation_cost", "2000.0"},
                {"monthly_savings", "1500.0"}, {"operating_cost", "500.0"},
                {"target_period_months", "24"}};
            string b = "{";
            for (auto& p : f) {
                if (p.first == skip) continue;
                if (b.size() > 1) b += ",";
                b += "\"" + p.first + "\":" + p.second;
            }
            return b + "}";
        };
        auto err = [](const string& b) { return validate(parse(b)); };
        auto ok  = [&](const string& b) { return err(b).empty(); };
        auto rej = [&](const string& b, const string& msg) { return err(b) == msg; };

        // Контрольный пример: 8000 + 2000, экономия 1500, поддержка 500, 24 мес.
        Output c    = calculate(parse(body("8000.0", "2000.0", "1500.0", "500.0", "24")));
        // Дробный срок окупаемости: 1000 / 300 = 3.33(3)
        Output frac = calculate(parse(body("1000", "0", "300", "0", "12")));
        // Убыточный горизонт: вложения 10000, выгода 500/мес. за 12 мес.
        Output loss = calculate(parse(body("10000", "0", "500", "0", "12")));
        // Без техподдержки: 5000 / 1000 = 5 мес.
        Output free = calculate(parse(body("5000", "0", "1000", "0", "12")));

        return {
            // ── Корректные данные ──
            {"correct",  "Control example: payback_period_months = 10.0",
                near(c.payback_period_months, 10.0)},
            {"correct",  "Control example: roi_percentage = 140.0",
                near(c.roi_percentage, 140.0)},
            {"correct",  "Control example: JSON response format",
                to_json(c) == "{\"payback_period_months\":10.00,\"roi_percentage\":140.00}"},
            {"correct",  "Fractional payback 1000/300: 3.33 months, ROI = 260.0",
                to_json(frac) == "{\"payback_period_months\":3.33,\"roi_percentage\":260.00}"
                && near(frac.roi_percentage, 260.0)},
            {"correct",  "Loss over horizon: ROI = -40.0, payback = 20.0 months",
                near(loss.roi_percentage, -40.0) && near(loss.payback_period_months, 20.0)},

            // ── Граничные значения ──
            {"boundary", "capital_expense = 1000.0 accepted",
                ok(body("1000.0", "0", "100", "0", "12"))},
            {"boundary", "capital_expense = 999.99 rejected",
                rej(body("999.99", "0", "100", "0", "12"), "capital_expense must be >= 1000.0")},
            {"boundary", "implementation_cost = 0 accepted",
                ok(body("1000", "0", "100", "0", "12"))},
            {"boundary", "operating_cost = 0 accepted, payback = 5.0",
                ok(body("5000", "0", "1000", "0", "12")) && near(free.payback_period_months, 5.0)},
            {"boundary", "monthly_savings = 1.1 * operating_cost accepted (11 vs 10)",
                ok(body("1000", "0", "11", "10", "12")) && ok(body("1000", "0", "1100", "1000", "12"))},
            {"boundary", "monthly_savings < 1.1 * operating_cost rejected (10.99 vs 10)",
                rej(body("1000", "0", "10.99", "10", "12"),
                    "monthly_savings must be >= operating_cost * 1.1")},
            {"boundary", "target_period_months = 3 and 120 accepted",
                ok(body("1000", "0", "100", "0", "3")) && ok(body("1000", "0", "100", "0", "120"))},
            {"boundary", "target_period_months = 2 and 121 rejected",
                rej(body("1000", "0", "100", "0", "2"),   "target_period_months must be in [3, 120]") &&
                rej(body("1000", "0", "100", "0", "121"), "target_period_months must be in [3, 120]")},

            // ── Неверные данные ──
            {"invalid",  "monthly_savings = 0 and < 0 rejected",
                rej(body("1000", "0", "0",  "0", "12"), "monthly_savings must be > 0.0") &&
                rej(body("1000", "0", "-5", "0", "12"), "monthly_savings must be > 0.0")},
            {"invalid",  "implementation_cost < 0 rejected",
                rej(body("1000", "-0.01", "100", "0", "12"), "implementation_cost must be >= 0.0")},
            {"invalid",  "operating_cost < 0 rejected",
                rej(body("1000", "0", "100", "-1", "12"), "operating_cost must be >= 0.0")},
            {"invalid",  "Text, string number, null, true instead of number rejected",
                rej(body("\"abc\"", "0", "100", "0", "12"), "capital_expense must be a number") &&
                rej(body("1000", "\"5\"", "100", "0", "12"), "implementation_cost must be a number") &&
                rej(body("1000", "0", "null", "0", "12"),    "monthly_savings must be a number") &&
                rej(body("1000", "0", "100", "true", "12"),  "operating_cost must be a number")},
            {"invalid",  "Fractional target_period_months (24.5) rejected",
                rej(body("1000", "0", "100", "0", "24.5"), "target_period_months must be an integer")},

            // ── Неполные данные ──
            {"incomplete", "Each of the 5 fields missing -> rejected",
                rej(without("capital_expense"),     "missing field: capital_expense") &&
                rej(without("implementation_cost"), "missing field: implementation_cost") &&
                rej(without("monthly_savings"),     "missing field: monthly_savings") &&
                rej(without("operating_cost"),      "missing field: operating_cost") &&
                rej(without("target_period_months"),"missing field: target_period_months")},
            {"incomplete", "Empty body, {}, non-object, broken JSON rejected",
                !err("").empty() && !err("{}").empty() && !err("[1,2,3]").empty() &&
                !err("hello").empty() &&
                !err(body("1000", "0", "100", "0", "12").substr(0, 30)).empty()},
        };
    }

    inline void init_routes(Server& svr) {

        // ─── POST /works/calc-individual ────────────────────────────────────
        svr.Post("/api/v1.1/works/calc-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { Auth::fail(res, 401, "Unauthorized"); return; }

            auto in = TaskVariant::parse(req.body);

            string err = TaskVariant::validate(in);
            if (!err.empty()) {
                // [FIX #7] Неудачная валидация фиксируется в журнале (для
                // счётчика failed_validations), в works не пишется.
                write_log("VALIDATION", "calc-individual by " + name + ": " + err);
                Auth::fail(res, 400, err);
                return;
            }

            auto out = TaskVariant::calculate(in);
            string result = TaskVariant::to_json(out);

            // Вход сохраняем в каноническом виде (из разобранных значений).
            db_run("INSERT INTO works (user_id,datetime,input_json,result_json) "
                   "VALUES (?,?,?,?);",
                   {to_string(uid), now_iso(), TaskVariant::input_to_json(in), result});
            res.set_content(result, "application/json");
        });

        // ─── GET /works/history-individual ──────────────────────────────────
        svr.Get("/api/v1.1/works/history-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { Auth::fail(res, 401, "Unauthorized"); return; }

            int limit = MAX_HISTORY_LIMIT;
            if (req.has_param("limit")) {
                try { limit = max(1, min(stoi(req.get_param_value("limit")), limit)); }
                catch (...) {}
            }

            JArr arr;
            for (auto& r : db_all(
                "SELECT id,datetime,input_json,result_json FROM works "
                "WHERE user_id=? AND input_json LIKE ? "
                "ORDER BY id DESC LIMIT ?;",
                {to_string(uid), VARIANT_MARK, to_string(limit)})) {
                JObj o;
                o.int_("id", stoll(r[0]));
                o.str("datetime", r[1]);
                o.raw("input", r[2]);
                o.raw("result", r[3]);
                arr.add(o.str());
            }
            res.set_content(arr.str(), "application/json");
        });

        // ─── GET /admin/run-tests-individual ────────────────────────────────
        svr.Get("/api/v1.1/admin/run-tests-individual", [](const Request& req, Response& res) {
            string role, name;
            if (!Auth::auth(req, role, name)) { Auth::fail(res, 401, "Unauthorized"); return; }
            if (!Auth::admin(role))           { Auth::fail(res, 403, "Forbidden"); return; }

            auto tests = run_variant_tests();
            int passed = 0;
            JArr cases;
            for (size_t i = 0; i < tests.size(); ++i) {
                if (tests[i].ok) passed++;
                JObj o;
                o.int_("tc_id", (long long)(i + 1));
                o.str("group", tests[i].group);
                o.str("name", tests[i].name);
                o.str("status", tests[i].ok ? "PASSED" : "FAILED");
                cases.add(o.str());
            }
            int total = (int)tests.size();
            JObj rep;
            rep.str("module", "Variant 6: ROI & Payback Estimator");
            rep.str("status", passed == total ? "success" : "failed");
            rep.int_("total_tests", total);
            rep.int_("passed", passed);
            rep.int_("failed", total - passed);
            rep.raw("test_cases", cases.str());
            res.set_content(rep.str(), "application/json");
        });
    }
}
