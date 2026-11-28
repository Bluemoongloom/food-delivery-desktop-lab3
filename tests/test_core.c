#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../code/model.h"

static int checks = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                #expression); \
        exit(1); \
    } \
} while (0)

static App *new_app(const char *file)
{
    App *app = (App *)calloc(1, sizeof(App));
    CHECK(app != NULL);
    app_init(app, file);
    app_seed(app);
    CHECK(app->data.user_count == 4);
    CHECK(app->data.dish_count == 8);
    return app;
}

static void login(App *app, const char *name)
{
    auth_logout(app);
    CHECK(auth_login(app, name, "123456") != 0);
}

static int place_one(App *app, const char *key, int quantity)
{
    int order_id;
    login(app, "customer");
    CHECK(cart_add(app, 1, quantity));
    order_id = order_place(app, key, "校园东区",
                           "东区宿舍 5 号楼", "13800000004", "少辣");
    CHECK(order_id != 0);
    return order_id;
}

static void test_flow(void)
{
    App *app = new_app("test_flow.dat");
    App *reopened = (App *)calloc(1, sizeof(App));
    int order_id, stock_before;
    Order *order;
    CHECK(reopened != NULL);
    stock_before = app_dish(app, 1)->available;
    order_id = place_one(app, "case-flow", 2);
    CHECK(app_dish(app, 1)->available == stock_before - 2);
    CHECK(app_dish(app, 1)->reserved == 2);
    CHECK(order_place(app, "case-flow", "校园东区",
                      "东区宿舍 5 号楼", "13800000004", "") == order_id);
    CHECK(app->data.order_count == 1);
    CHECK(order_pay(app, order_id, -1));
    CHECK(app_order(app, order_id)->payment_unknown == 1);
    CHECK(order_pay(app, order_id, 0));
    CHECK(order_pay(app, order_id, 1));
    CHECK(!order_pay(app, order_id, 1));
    CHECK(app_order(app, order_id)->status == ORDER_PAID);
    login(app, "merchant");
    CHECK(merchant_accept(app, order_id));
    CHECK(app_dish(app, 1)->reserved == 0);
    CHECK(app->data.items[0].hold_state == 2);
    CHECK(merchant_ready(app, order_id));
    login(app, "courier");
    CHECK(courier_take(app, order_id));
    CHECK(app_order(app, order_id)->status == ORDER_READY);
    CHECK(courier_pickup(app, order_id));
    CHECK(courier_deliver(app, order_id));
    order = app_order(app, order_id);
    CHECK(order->status == ORDER_COMPLETED);
    CHECK(order->completed_at != 0);
    login(app, "customer");
    CHECK(review_submit(app, order_id, 5, "送达及时，口味正常"));
    CHECK(!review_submit(app, order_id, 4, "重复评价"));
    CHECK(complaint_submit(app, order_id, "包装有一点破损"));
    CHECK(refund_apply(app, order_id, "申请售后退款") == 1);
    login(app, "admin");
    CHECK(complaint_handle(app, 1, "已经联系商家核实"));
    CHECK(refund_decide(app, 1, 1, "同意整单退回"));
    CHECK(app_order(app, order_id)->status == ORDER_COMPLETED);
    CHECK(app_refund(app, 1)->status == REFUND_DONE);
    CHECK(app_valid_state(&app->data));
    app_init(reopened, "test_flow.dat");
    CHECK(app_load(reopened) == 1);
    CHECK(reopened->data.order_count == 1);
    CHECK(app_order(reopened, 1)->status == ORDER_COMPLETED);
    CHECK(app_review_for_order(reopened, 1) != NULL);
    free(reopened);
    free(app);
    remove("test_flow.dat");
}

static void test_cancel_and_timeout(void)
{
    App *app = new_app("test_timeout.dat");
    int id1, id2, id3;
    int start_stock = app_dish(app, 1)->available;
    id1 = place_one(app, "cancel-before-pay", 1);
    CHECK(order_cancel(app, id1, "不需要了"));
    CHECK(app_dish(app, 1)->available == start_stock);
    CHECK(app->data.items[0].hold_state == 3);
    CHECK(app_order(app, id1)->status == ORDER_CANCELLED);
    id2 = place_one(app, "payment-timeout", 1);
    app_order(app, id2)->created_at -= TIMEOUT_PAYMENT + 1;
    CHECK(app_tick(app, time(NULL)) == 1);
    CHECK(app_order(app, id2)->status == ORDER_CLOSED);
    CHECK(app_dish(app, 1)->available == start_stock);
    id3 = place_one(app, "accept-timeout", 1);
    CHECK(order_pay(app, id3, 1));
    app_order(app, id3)->paid_at -= TIMEOUT_ACCEPT + 1;
    CHECK(app_tick(app, time(NULL)) == 1);
    CHECK(app_order(app, id3)->status == ORDER_CANCELLED);
    CHECK(app_order(app, id3)->refund_id == 1);
    CHECK(app_refund(app, 1)->status == REFUND_DONE);
    CHECK(app_dish(app, 1)->available == start_stock);
    free(app);
    remove("test_timeout.dat");
}

static void test_permissions(void)
{
    App *app = new_app("test_permissions.dat");
    int order_id = place_one(app, "permissions", 1);
    login(app, "courier");
    CHECK(!merchant_accept(app, order_id));
    CHECK(!order_pay(app, order_id, 1));
    CHECK(!courier_take(app, order_id));
    login(app, "customer");
    CHECK(!order_place(app, "wrong-area", "校园西区",
                       "西区宿舍", "13800000004", ""));
    CHECK(order_pay(app, order_id, 1));
    login(app, "merchant");
    CHECK(!merchant_set_dish_stock(app, 1, -1, "错误数量"));
    CHECK(!merchant_reject(app, order_id, ""));
    CHECK(merchant_reject(app, order_id, "厨房临时停电"));
    CHECK(app_order(app, order_id)->status == ORDER_CANCELLED);
    CHECK(app_refund(app, 1)->status == REFUND_DONE);
    login(app, "admin");
    CHECK(!admin_set_user_active(app, 1, 0));
    CHECK(admin_set_user_active(app, 3, 0));
    auth_logout(app);
    CHECK(!auth_login(app, "courier", "123456"));
    free(app);
    remove("test_permissions.dat");
}

static void test_repeat_delivery_exception(void)
{
    App *app = new_app("test_exception.dat");
    int order_id = place_one(app, "repeat-exception", 1);
    CHECK(order_pay(app, order_id, 1));
    login(app, "merchant");
    CHECK(merchant_accept(app, order_id));
    CHECK(merchant_ready(app, order_id));
    login(app, "courier");
    CHECK(courier_take(app, order_id));
    CHECK(courier_exception(app, order_id, "第一次联系不上顾客"));
    login(app, "admin");
    CHECK(admin_resolve_exception(app, order_id, 0, "继续配送"));
    login(app, "courier");
    CHECK(courier_exception(app, order_id, "再次联系不上顾客"));
    login(app, "admin");
    CHECK(admin_resolve_exception(app, order_id, 1, "无法交付"));
    CHECK(app_order(app, order_id)->status == ORDER_CANCELLED);
    CHECK(app_refund(app, 1)->status == REFUND_DONE);
    free(app);
    remove("test_exception.dat");
}

static void test_input_and_file_validation(void)
{
    App *app = new_app("test_validation.dat");
    int value = -1;
    int order_id;
    CHECK(app_parse_int("0", 0, 99, &value) && value == 0);
    CHECK(app_parse_int("99", 0, 99, &value) && value == 99);
    CHECK(!app_parse_int("abc", 0, 99, &value));
    CHECK(!app_parse_int("1x", 0, 99, &value));
    CHECK(!app_parse_int("-1", 0, 99, &value));
    CHECK(!app_parse_int("100", 0, 99, &value));
    CHECK(!app_parse_int("", 0, 99, &value));
    CHECK(!app_parse_int(NULL, 0, 99, &value));
    CHECK(!app_parse_int("99999999999999999999", 0, 999, &value));
    CHECK(!app_parse_int("1", 0, 99, NULL));
    CHECK(app_valid_state(&app->data));
    app->data.dishes[0].store_id = MAX_STORES;
    CHECK(!app_valid_state(&app->data));
    app->data.dishes[0].store_id = 1;
    order_id = place_one(app, "file-validation", 1);
    app->data.items[0].order_id = MAX_ORDERS;
    CHECK(!app_valid_state(&app->data));
    app->data.items[0].order_id = order_id;
    app->data.orders[0].customer_id = MAX_USERS;
    CHECK(!app_valid_state(&app->data));
    app->data.orders[0].customer_id = 4;
    CHECK(app_valid_state(&app->data));
    free(app);
    remove("test_validation.dat");
}

int main(void)
{
    test_flow();
    test_cancel_and_timeout();
    test_permissions();
    test_repeat_delivery_exception();
    test_input_and_file_validation();
    printf("PASS: %d checks, "
           "flow / timeout / permissions / reload / input / file / "
           "exceptions\n",
           checks);
    return 0;
}
