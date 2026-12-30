#include "R5BenchmarkPlan.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_benchmark_plan_tests
{
using namespace xray::render::r5;

void Require(bool condition, const char* message)
{
    if (condition)
        return;
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void PlanIsRead()
{
    R5BenchmarkPlan plan;
    std::string error;
    Require(parse_r5_benchmark_plan("output a folder/results\nseconds 90.5\nsettle 2\nwarm 5\nmeasure 7\n"
        "view cellar\nrun 0 run_string f(1, 2)\nrun 1.5 g_god on\n\nview village\n"
        "variant baseline\nvariant fast\nfolder bench/variants/fast\nset r2_sun off\nset r2_smaa off\n",
        plan, error), "a valid plan is rejected");
    Require(plan.output == "a folder/results" && plan.seconds == 90.5 && plan.settle_seconds == 2 &&
        plan.warm_frames == 5 && plan.measured_frames == 7, "wrong numbers");
    Require(plan.views.size() == 2 && plan.views[0].name == "cellar" && plan.views[0].commands.size() == 2 &&
        plan.views[0].commands[0].text == "run_string f(1, 2)" && plan.views[0].commands[1].seconds == 1.5 &&
        plan.views[1].commands.empty(), "wrong views");
    Require(plan.variants.size() == 2 && plan.variants[0].folder.empty() &&
        plan.variants[1].folder == "bench/variants/fast" && plan.variants[1].settings.size() == 2 &&
        plan.variants[1].settings[1] == "r2_smaa off", "wrong variants");
}

void BadPlansNameTheLine()
{
    R5BenchmarkPlan plan;
    std::string error;
    for (const char* text : {"output a\nseconds x\n", "output a\nseconds -1\n", "output a\nmeasure 0\n",
        "output a\nrun 0 early\n", "output a\nset early\n", "output a\nunknown 1\n", "output a\nview\n"})
    {
        Require(!parse_r5_benchmark_plan(text, plan, error), text);
        Require(error.starts_with("line 2 "), "the error does not name the line");
    }
    Require(!parse_r5_benchmark_plan("output a\nview b\n", plan, error), "a plan without variants is accepted");
    Require(!parse_r5_benchmark_plan("", plan, error), "an empty plan is accepted");
}

void PicturesAreCompared()
{
    // The fourth channel does not count.
    const std::array<std::uint8_t, 8> first = {10, 20, 30, 0, 0, 0, 255, 255};
    const std::array<std::uint8_t, 8> second = {10, 22, 30, 255, 0, 100, 255, 255};
    const R5PictureDifference same = compare_r5_pictures(first, first);
    Require(same.largest == 0 && same.mean == 0 && same.changed == 0, "equal pictures differ");
    const R5PictureDifference difference = compare_r5_pictures(first, second);
    Require(difference.largest == 100 && difference.mean == 102. / 6 && difference.changed == .5,
        "wrong difference");
    Require(difference.picture[1] == 16 && difference.picture[3] == 255 && difference.picture[5] == 255,
        "wrong picture of the difference");
}
} // namespace r5_benchmark_plan_tests

int R5BenchmarkPlanTests(int, char**)
{
    using namespace r5_benchmark_plan_tests;
    PlanIsRead();
    BadPlansNameTheLine();
    PicturesAreCompared();
    return EXIT_SUCCESS;
}
