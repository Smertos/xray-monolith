#include "R5ModelPool.h"

#include <cstdlib>
#include <iostream>

namespace r5_model_pool_tests
{
using xray::render::r5::R5ModelPool;

struct Model
{
};

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void only_enrolled_models_are_pooled()
{
    R5ModelPool<Model> pool;
    Model model;
    Model particles;
    pool.enroll(&model, "wpn_ak74");
    require(!pool.park(&particles), "a model outside the registry was pooled");
    require(!pool.reuse("wpn_ak74"), "a live model was handed out twice");
    require(pool.park(&model) && pool.park(&model), "an enrolled model was not pooled");
    require(pool.parked_models().size() == 1, "a second deletion pooled the model twice");
    require(!pool.reuse("wpn_pm"), "a model was reused under another name");
    require(pool.reuse("wpn_ak74") == &model && !pool.reuse("wpn_ak74"),
        "a pooled model was not reused exactly once");
}

void the_longest_deleted_model_is_reused_first()
{
    R5ModelPool<Model> pool;
    Model first;
    Model second;
    pool.enroll(&first, "wpn_ak74");
    pool.enroll(&second, "wpn_ak74");
    pool.park(&second);
    pool.park(&first);
    require(pool.reuse("wpn_ak74") == &second && pool.reuse("wpn_ak74") == &first,
        "a freshly deleted model was reused while an older one was available");
}

void destroyed_models_leave_the_pool()
{
    R5ModelPool<Model> pool;
    Model parked;
    Model live;
    pool.enroll(&parked, "wpn_ak74");
    pool.enroll(&live, "wpn_ak74");
    pool.park(&parked);
    pool.forget(&parked);
    pool.forget(&parked);
    require(!pool.reuse("wpn_ak74"), "a destroyed model was reused");
    pool.forget(&live);
    require(!pool.park(&live), "a destroyed model stayed in the registry");
}
} // namespace r5_model_pool_tests

int R5ModelPoolTests(int, char**)
{
    using namespace r5_model_pool_tests;

    only_enrolled_models_are_pooled();
    the_longest_deleted_model_is_reused_first();
    destroyed_models_leave_the_pool();
    return EXIT_SUCCESS;
}
