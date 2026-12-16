#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    return app;
}

static void login(App *app, const char *name, const char *password)
{
    auth_logout(app);
    CHECK(auth_login(app, name, password) != 0);
}

int main(void)
{
    App *app = new_app("test_integration.dat");
    App *reopened = (App *)calloc(1, sizeof(App));
    const char *account = "integration_user";
    int order_id, food, packaging, delivery;
    CHECK(reopened != NULL);

    /* 自顶向下：用测试驱动代替界面，按顾客视角走完整条业务链。 */
    CHECK(auth_register(app, account, "13900000001", "abc123") > 0);
    CHECK(auth_login(app, account, "abc123") > 0);
    CHECK(cart_add(app, 1, 2));
    CHECK(cart_add(app, 2, 1));
    CHECK(cart_totals(app, &food, &packaging, &delivery));
    CHECK(food == 2680 * 2 + 2380);
    CHECK(packaging == 300);
    CHECK(delivery == 300);
    order_id = order_place(app, "integration-1", "校园东区",
                           "东区宿舍 8 号楼 203", "13900000001", "不放葱");
    CHECK(order_id > 0);
    CHECK(app->data.order_count == 1);
    CHECK(app_dish(app, 1)->available == 18);
    CHECK(app_dish(app, 1)->reserved == 2);
    CHECK(app_dish(app, 2)->available == 19);
    CHECK(order_place(app, "integration-1", "校园东区",
                      "东区宿舍 8 号楼 203", "13900000001", "") == order_id);
    CHECK(order_pay(app, order_id, 1));
    CHECK(app_order(app, order_id)->status == ORDER_PAID);

    login(app, "merchant", "123456");
    CHECK(merchant_accept(app, order_id));
    CHECK(app_dish(app, 1)->reserved == 0);
    CHECK(app_dish(app, 1)->available == 18);
    CHECK(app->data.items[0].hold_state == 2);
    CHECK(merchant_ready(app, order_id));
    CHECK(app_order(app, order_id)->status == ORDER_READY);

    login(app, "courier", "123456");
    CHECK(courier_take(app, order_id));
    CHECK(courier_pickup(app, order_id));
    CHECK(courier_deliver(app, order_id));
    CHECK(app_order(app, order_id)->status == ORDER_COMPLETED);
    CHECK(app_order(app, order_id)->completed_at != 0);

    login(app, account, "abc123");
    CHECK(review_submit(app, order_id, 5, "包装完好，配送准时"));
    CHECK(complaint_submit(app, order_id, "汤有些凉"));
    CHECK(refund_apply(app, order_id, "与商家协商后退差价") > 0);

    login(app, "merchant", "123456");
    CHECK(review_reply(app, 1, "感谢反馈，我们会注意保温"));
    login(app, "admin", "123456");
    CHECK(complaint_handle(app, 1, "已核实并提醒商家"));
    CHECK(refund_decide(app, 1, 1, "同意退款"));
    CHECK(app_refund(app, 1)->status == REFUND_DONE);
    CHECK(app_order(app, order_id)->status == ORDER_COMPLETED);
    CHECK(app_valid_state(&app->data));

    app_init(reopened, "test_integration.dat");
    CHECK(app_load(reopened) == 1);
    CHECK(reopened->data.user_count == 5);
    CHECK(reopened->data.order_count == 1);
    CHECK(reopened->data.review_count == 1);
    CHECK(reopened->data.complaint_count == 1);
    CHECK(reopened->data.refund_count == 1);
    CHECK(app_order(reopened, 1)->status == ORDER_COMPLETED);
    CHECK(app_review_for_order(reopened, 1) != NULL);
    CHECK(app_refund(reopened, 1)->status == REFUND_DONE);
    CHECK(auth_login(reopened, account, "abc123") > 0);

    free(reopened);
    free(app);
    remove("test_integration.dat");
    printf("PASS: %d checks, integration (register/order/pay/deliver/"
           "review/refund/reload)\n", checks);
    return 0;
}
