#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "model.h"

static int valid_text(const char *text, size_t max_bytes)
{
    size_t length;
    if (text == NULL) return 0;
    length = strlen(text);
    return length > 0 && length < max_bytes;
}

static User *current_user(App *app)
{
    User *user = app_user(app, app->current_user_id);
    if (user != NULL && user->active) return user;
    return NULL;
}

static int require_role(App *app, Role role)
{
    User *user = current_user(app);
    if (user == NULL || user->role != role) {
        app_set_error(app, "当前账号没有执行此操作的权限。");
        return 0;
    }
    return 1;
}

static int make_salt(char *buffer, size_t size)
{
    unsigned char random_bytes[16];
    int i;
    if (size < 33) return 0;
    if (BCryptGenRandom(NULL, random_bytes, sizeof(random_bytes),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return 0;
    for (i = 0; i < 16; ++i)
        snprintf(buffer + i * 2, size - (size_t)i * 2, "%02x", random_bytes[i]);
    buffer[32] = '\0';
    return 1;
}

static int hash_password(const char *salt, const char *password,
                         char *output, size_t size)
{
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;
    BYTE digest[32];
    DWORD digest_size = sizeof(digest);
    int i;
    if (size < 65) return 0;
    if (!CryptAcquireContextA(&provider, NULL, NULL, PROV_RSA_AES,
                              CRYPT_VERIFYCONTEXT)) return 0;
    if (!CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash)) {
        CryptReleaseContext(provider, 0);
        return 0;
    }
    if (!CryptHashData(hash, (const BYTE *)salt, (DWORD)strlen(salt), 0) ||
        !CryptHashData(hash, (const BYTE *)password,
                       (DWORD)strlen(password), 0) ||
        !CryptGetHashParam(hash, HP_HASHVAL, digest, &digest_size, 0)) {
        CryptDestroyHash(hash);
        CryptReleaseContext(provider, 0);
        return 0;
    }
    for (i = 0; i < 32; ++i)
        snprintf(output + i * 2, size - (size_t)i * 2, "%02x", digest[i]);
    output[64] = '\0';
    CryptDestroyHash(hash);
    CryptReleaseContext(provider, 0);
    return 1;
}

static int create_user(App *app, Role role, const char *name,
                       const char *phone, const char *password, int store_id)
{
    User *user;
    int i;
    if (app->data.user_count >= MAX_USERS) {
        app_set_error(app, "账号数量已到上限。");
        return 0;
    }
    if (!valid_text(name, NAME_LEN) || !valid_text(phone, PHONE_LEN) ||
        password == NULL || strlen(password) < 6 || strlen(password) > 64) {
        app_set_error(app, "请输入姓名、电话和 6 至 64 位密码。");
        return 0;
    }
    for (i = 0; i < app->data.user_count; ++i) {
        if (strcmp(app->data.users[i].name, name) == 0) {
            app_set_error(app, "用户名已存在。");
            return 0;
        }
    }
    user = &app->data.users[app->data.user_count];
    memset(user, 0, sizeof(*user));
    user->id = app->data.user_count + 1;
    user->role = role;
    user->active = 1;
    user->store_id = store_id;
    app_copy(user->name, sizeof(user->name), name);
    app_copy(user->phone, sizeof(user->phone), phone);
    if (!make_salt(user->salt, sizeof(user->salt)) ||
        !hash_password(user->salt, password,
                       user->password_hash, sizeof(user->password_hash))) {
        memset(user, 0, sizeof(*user));
        app_set_error(app, "密码处理失败。");
        return 0;
    }
    app->data.user_count++;
    return user->id;
}

int auth_login(App *app, const char *name, const char *password)
{
    int i;
    char candidate[65];
    if (name == NULL || password == NULL) {
        app_set_error(app, "请输入用户名和密码。");
        return 0;
    }
    for (i = 0; i < app->data.user_count; ++i) {
        User *user = &app->data.users[i];
        if (strcmp(user->name, name) != 0) continue;
        if (!user->active) {
            app_set_error(app, "账号已停用。");
            return 0;
        }
        if (!hash_password(user->salt, password,
                           candidate, sizeof(candidate))) {
            app_set_error(app, "无法校验密码。");
            return 0;
        }
        if (strcmp(user->password_hash, candidate) != 0) break;
        app->current_user_id = user->id;
        cart_clear(app);
        app_audit(app, user->id, 0, "登录", "桌面端登录");
        app_save(app);
        return user->id;
    }
    app_set_error(app, "用户名或密码错误。");
    return 0;
}

void auth_logout(App *app)
{
    if (app->current_user_id != 0) {
        app_audit(app, app->current_user_id, 0, "退出", "桌面端退出");
        app_save(app);
    }
    app->current_user_id = 0;
    cart_clear(app);
}

int auth_register(App *app, const char *name,
                  const char *phone, const char *password)
{
    int id = create_user(app, ROLE_CUSTOMER, name, phone, password, 0);
    if (id != 0) {
        app_audit(app, id, 0, "注册", "顾客自行注册");
        if (!app_save(app)) return 0;
    }
    return id;
}

int admin_create_user(App *app, Role role, const char *name,
                      const char *phone, const char *password, int store_id)
{
    int id;
    if (!require_role(app, ROLE_ADMIN)) return 0;
    if (role != ROLE_MERCHANT && role != ROLE_COURIER) {
        app_set_error(app, "管理员只能开通商家或配送员账号。");
        return 0;
    }
    if (role == ROLE_MERCHANT && app_store(app, store_id) == NULL) {
        app_set_error(app, "商家需要关联现有店铺。");
        return 0;
    }
    id = create_user(app, role, name, phone, password, store_id);
    if (id) {
        app_audit(app, app->current_user_id, 0, "开通账号", name);
        if (!app_save(app)) return 0;
    }
    return id;
}

int admin_set_user_active(App *app, int user_id, int active)
{
    User *target;
    if (!require_role(app, ROLE_ADMIN)) return 0;
    target = app_user(app, user_id);
    if (target == NULL || target->role == ROLE_ADMIN) {
        app_set_error(app, "不能修改此账号。");
        return 0;
    }
    target->active = active ? 1 : 0;
    app_audit(app, app->current_user_id, 0,
              active ? "启用账号" : "停用账号", target->name);
    return app_save(app);
}

void app_seed(App *app)
{
    Store *store;
    Dish *dish;
    static const char *names[] = {
        "番茄牛腩饭", "香菇鸡腿饭", "青椒肉丝饭", "鲜虾云吞面",
        "菌菇盖饭", "柠檬气泡水", "照烧鸡肉饭", "南瓜浓汤"
    };
    static const int prices[] = {2680, 2380, 2200, 2490,
                                 2100, 680, 2590, 980};
    int i;
    memset(&app->data, 0, sizeof(app->data));
    app->data.magic = 0x5949434eU;
    app->data.version = 1;
    store = &app->data.stores[0];
    store->id = 1;
    store->merchant_id = 2;
    store->open = 1;
    store->delivery_fee_fen = 300;
    app_copy(store->name, sizeof(store->name), "一餐不误·校园店");
    app_copy(store->region, sizeof(store->region), "校园东区");
    app->data.store_count = 1;
    create_user(app, ROLE_ADMIN, "admin", "13800000001", "123456", 0);
    create_user(app, ROLE_MERCHANT, "merchant", "13800000002", "123456", 1);
    create_user(app, ROLE_COURIER, "courier", "13800000003", "123456", 0);
    create_user(app, ROLE_CUSTOMER, "customer", "13800000004", "123456", 0);
    for (i = 0; i < 8; ++i) {
        dish = &app->data.dishes[i];
        dish->id = i + 1;
        dish->store_id = 1;
        dish->on_shelf = 1;
        dish->price_fen = prices[i];
        dish->packaging_fen = 100;
        dish->available = 20;
        dish->version = 1;
        app_copy(dish->name, sizeof(dish->name), names[i]);
        app_copy(dish->category, sizeof(dish->category),
                 i == 5 ? "饮品" : (i == 7 ? "汤品" : "主食"));
    }
    app->data.dish_count = 8;
    app_audit(app, 0, 0, "初始化", "建立演示店铺与四类账号");
    app_save(app);
}

void cart_clear(App *app)
{
    memset(&app->cart, 0, sizeof(app->cart));
}

int cart_add(App *app, int dish_id, int quantity)
{
    Dish *dish;
    Store *store;
    int i;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    if (quantity < 1 || quantity > 99) {
        app_set_error(app, "单项数量需在 1 至 99 之间。");
        return 0;
    }
    dish = app_dish(app, dish_id);
    if (dish == NULL) {
        app_set_error(app, "未找到菜品。");
        return 0;
    }
    store = app_store(app, dish->store_id);
    if (!dish->on_shelf || store == NULL || !store->open) {
        app_set_error(app, "菜品已下架或店铺暂停营业。");
        return 0;
    }
    if (app->cart.count > 0 && app->cart.store_id != dish->store_id) {
        app_set_error(app, "一笔订单只能购买同一家店的菜品。");
        return 0;
    }
    for (i = 0; i < app->cart.count; ++i) {
        if (app->cart.lines[i].dish_id != dish_id) continue;
        if (app->cart.lines[i].quantity + quantity > 99) {
            app_set_error(app, "合并后数量超过 99。");
            return 0;
        }
        app->cart.lines[i].quantity += quantity;
        return 1;
    }
    if (app->cart.count == MAX_CART) {
        app_set_error(app, "购物车菜品种类已到上限。");
        return 0;
    }
    app->cart.store_id = dish->store_id;
    app->cart.lines[app->cart.count].dish_id = dish_id;
    app->cart.lines[app->cart.count].quantity = quantity;
    app->cart.count++;
    return 1;
}

int cart_change(App *app, int dish_id, int quantity)
{
    int i;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    if (quantity < 0 || quantity > 99) {
        app_set_error(app, "数量需在 0 至 99 之间。");
        return 0;
    }
    for (i = 0; i < app->cart.count; ++i) {
        if (app->cart.lines[i].dish_id != dish_id) continue;
        if (quantity == 0) {
            memmove(&app->cart.lines[i], &app->cart.lines[i + 1],
                    sizeof(CartLine) * (size_t)(app->cart.count - i - 1));
            app->cart.count--;
            if (app->cart.count == 0) app->cart.store_id = 0;
        } else {
            app->cart.lines[i].quantity = quantity;
        }
        return 1;
    }
    app_set_error(app, "购物车中没有这道菜。");
    return 0;
}

int cart_totals(App *app, int *food, int *packaging, int *delivery)
{
    Store *store;
    int i;
    *food = 0;
    *packaging = 0;
    *delivery = 0;
    if (app->cart.count == 0) return 0;
    store = app_store(app, app->cart.store_id);
    if (store == NULL) return 0;
    *delivery = store->delivery_fee_fen;
    for (i = 0; i < app->cart.count; ++i) {
        CartLine *line = &app->cart.lines[i];
        Dish *dish = app_dish(app, line->dish_id);
        if (dish == NULL) return 0;
        *food += dish->price_fen * line->quantity;
        *packaging += dish->packaging_fen * line->quantity;
    }
    return 1;
}

int order_place(App *app, const char *request_id, const char *region,
                const char *address, const char *phone, const char *note)
{
    Store *store;
    Order *order;
    int food, packaging, delivery, i;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    if (!valid_text(request_id, NAME_LEN) ||
        !valid_text(region, NAME_LEN) ||
        !valid_text(address, TEXT_LEN) ||
        !valid_text(phone, PHONE_LEN) ||
        (note != NULL && strlen(note) >= TEXT_LEN)) {
        app_set_error(app, "订单编号、区域、地址或电话不能为空，且不能过长。");
        return 0;
    }
    for (i = 0; i < app->data.order_count; ++i) {
        order = &app->data.orders[i];
        if (order->customer_id == app->current_user_id &&
            strcmp(order->request_id, request_id) == 0) return order->id;
    }
    if (!cart_totals(app, &food, &packaging, &delivery)) {
        app_set_error(app, "购物车为空或数据无效。");
        return 0;
    }
    store = app_store(app, app->cart.store_id);
    if (store == NULL || !store->open || strcmp(store->region, region) != 0) {
        app_set_error(app, "店铺暂停营业，或配送区域不在服务范围内。");
        return 0;
    }
    if (app->data.order_count >= MAX_ORDERS ||
        app->data.item_count + app->cart.count > MAX_ITEMS) {
        app_set_error(app, "订单存储空间已满。");
        return 0;
    }
    for (i = 0; i < app->cart.count; ++i) {
        CartLine *line = &app->cart.lines[i];
        Dish *dish = app_dish(app, line->dish_id);
        if (dish == NULL || dish->store_id != store->id ||
            !dish->on_shelf || dish->available < line->quantity) {
            app_set_error(app, "部分菜品售罄或库存发生变化，请调整购物车。");
            return 0;
        }
    }
    order = &app->data.orders[app->data.order_count];
    memset(order, 0, sizeof(*order));
    order->id = app->data.order_count + 1;
    order->customer_id = app->current_user_id;
    order->store_id = store->id;
    order->food_fen = food;
    order->packaging_fen = packaging;
    order->delivery_fen = delivery;
    order->total_fen = food + packaging + delivery;
    order->status = ORDER_PENDING;
    order->version = 1;
    order->created_at = time(NULL);
    app_copy(order->request_id, sizeof(order->request_id), request_id);
    app_copy(order->region, sizeof(order->region), region);
    app_copy(order->address, sizeof(order->address), address);
    app_copy(order->phone, sizeof(order->phone), phone);
    app_copy(order->note, sizeof(order->note), note);
    app->data.order_count++;
    for (i = 0; i < app->cart.count; ++i) {
        CartLine *line = &app->cart.lines[i];
        Dish *dish = app_dish(app, line->dish_id);
        OrderItem *item = &app->data.items[app->data.item_count++];
        memset(item, 0, sizeof(*item));
        item->order_id = order->id;
        item->dish_id = dish->id;
        item->quantity = line->quantity;
        item->unit_price_fen = dish->price_fen;
        item->packaging_fen = dish->packaging_fen;
        item->hold_state = 1;
        app_copy(item->dish_name, sizeof(item->dish_name), dish->name);
        dish->available -= line->quantity;
        dish->reserved += line->quantity;
        dish->version++;
    }
    app_audit(app, app->current_user_id, order->id, "提交订单",
              "库存占用与订单同时写入");
    if (!app_save(app)) return 0;
    cart_clear(app);
    return order->id;
}

static void release_holds(App *app, Order *order)
{
    int i;
    for (i = 0; i < app->data.item_count; ++i) {
        OrderItem *item = &app->data.items[i];
        Dish *dish;
        if (item->order_id != order->id || item->hold_state != 1) continue;
        dish = app_dish(app, item->dish_id);
        if (dish != NULL) {
            dish->reserved -= item->quantity;
            dish->available += item->quantity;
            dish->version++;
        }
        item->hold_state = 3;
    }
}

static void consume_holds(App *app, Order *order)
{
    int i;
    for (i = 0; i < app->data.item_count; ++i) {
        OrderItem *item = &app->data.items[i];
        Dish *dish;
        if (item->order_id != order->id || item->hold_state != 1) continue;
        dish = app_dish(app, item->dish_id);
        if (dish != NULL) {
            dish->reserved -= item->quantity;
            dish->version++;
        }
        item->hold_state = 2;
    }
}

static int create_refund(App *app, Order *order,
                         int applicant, const char *reason, int automatic)
{
    Refund *refund;
    if (order->refund_id != 0) return order->refund_id;
    if (app->data.refund_count == MAX_REFUNDS) {
        app_set_error(app, "退款记录空间已满。");
        return 0;
    }
    refund = &app->data.refunds[app->data.refund_count];
    memset(refund, 0, sizeof(*refund));
    refund->id = app->data.refund_count + 1;
    refund->order_id = order->id;
    refund->applicant_id = applicant;
    refund->amount_fen = order->total_fen;
    refund->created_at = time(NULL);
    refund->status = automatic ? REFUND_DONE : REFUND_APPLIED;
    app_copy(refund->reason, sizeof(refund->reason), reason);
    if (automatic) app_copy(refund->response, sizeof(refund->response),
                            "模拟支付自动退回");
    app->data.refund_count++;
    order->refund_id = refund->id;
    app_audit(app, applicant, order->id,
              automatic ? "自动退款" : "申请退款", reason);
    return refund->id;
}

static int cancel_internal(App *app, Order *order,
                           int actor, const char *reason, int close)
{
    if (order->status == ORDER_CANCELLED || order->status == ORDER_CLOSED)
        return 1;
    if (order->status == ORDER_COMPLETED) {
        app_set_error(app, "已完成订单不能取消，可申请售后。");
        return 0;
    }
    if (order->status != ORDER_PENDING && order->refund_id == 0 &&
        app->data.refund_count == MAX_REFUNDS) {
        app_set_error(app, "退款记录空间已满，无法安全取消。");
        return 0;
    }
    release_holds(app, order);
    if (order->paid_at != 0) create_refund(app, order, actor, reason, 1);
    order->courier_id = 0;
    order->status = close ? ORDER_CLOSED : ORDER_CANCELLED;
    order->version++;
    app_audit(app, actor, order->id,
              close ? "到期关闭" : "取消订单", reason);
    return app_save(app);
}

int order_pay(App *app, int order_id, int result)
{
    Order *order;
    time_t now = time(NULL);
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || order->customer_id != app->current_user_id) {
        app_set_error(app, "只能支付自己的订单。");
        return 0;
    }
    if (result < -1 || result > 1) {
        app_set_error(app, "无效的模拟支付结果。");
        return 0;
    }
    if (order->paid_at != 0) {
        app_set_error(app, "订单已有一次有效收款，不能重复支付。");
        return 0;
    }
    order->payment_attempts++;
    if (result == -1) {
        order->payment_unknown = 1;
        app_audit(app, app->current_user_id, order_id,
                  "支付未知", "需再次查询或模拟结果");
        return app_save(app);
    }
    order->payment_unknown = 0;
    if (result == 0) {
        app_audit(app, app->current_user_id, order_id,
                  "支付失败", "模拟支付失败");
        return app_save(app);
    }
    if (order->status == ORDER_PENDING &&
        now < order->created_at + TIMEOUT_PAYMENT) {
        order->paid_at = now;
        order->status = ORDER_PAID;
        order->version++;
        app_audit(app, app->current_user_id, order_id,
                  "支付成功", "截止前确认收款");
        return app_save(app);
    }
    if (order->status == ORDER_PENDING)
        cancel_internal(app, order, 0, "支付截止已到", 1);
    order->paid_at = now;
    if (!create_refund(app, order, 0, "晚到支付自动退回", 1)) return 0;
    app_audit(app, app->current_user_id, order_id,
              "晚到收款", "订单保持关闭并登记退款");
    return app_save(app);
}

int order_cancel(App *app, int order_id, const char *reason)
{
    Order *order;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || order->customer_id != app->current_user_id) {
        app_set_error(app, "只能取消自己的订单。");
        return 0;
    }
    if (order->status != ORDER_PENDING && order->status != ORDER_PAID) {
        app_set_error(app, "当前阶段不能直接取消订单。");
        return 0;
    }
    if (!valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "请填写取消原因。");
        return 0;
    }
    return cancel_internal(app, order, app->current_user_id, reason, 0);
}

int merchant_set_store_open(App *app, int store_id, int open)
{
    Store *store;
    User *user;
    if (!require_role(app, ROLE_MERCHANT)) return 0;
    user = current_user(app);
    store = app_store(app, store_id);
    if (store == NULL || user->store_id != store_id) {
        app_set_error(app, "只能管理自己的店铺。");
        return 0;
    }
    store->open = open ? 1 : 0;
    app_audit(app, user->id, 0, open ? "恢复营业" : "暂停营业",
              store->name);
    return app_save(app);
}

int merchant_set_dish_stock(App *app, int dish_id, int available,
                            const char *reason)
{
    Dish *dish;
    User *user;
    char detail[TEXT_LEN];
    if (!require_role(app, ROLE_MERCHANT)) return 0;
    user = current_user(app);
    dish = app_dish(app, dish_id);
    if (dish == NULL || dish->store_id != user->store_id) {
        app_set_error(app, "只能管理自己店铺的菜品。");
        return 0;
    }
    if (available < 0 || available > 999 ||
        !valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "库存需在 0 至 999 之间，并填写调整原因。");
        return 0;
    }
    snprintf(detail, sizeof(detail), "%s: %d -> %d; %s", dish->name,
             dish->available, available, reason);
    dish->available = available;
    dish->version++;
    app_audit(app, user->id, 0, "调整库存", detail);
    return app_save(app);
}

static Order *merchant_order(App *app, int order_id)
{
    User *user;
    Order *order;
    if (!require_role(app, ROLE_MERCHANT)) return NULL;
    user = current_user(app);
    order = app_order(app, order_id);
    if (order == NULL || order->store_id != user->store_id) {
        app_set_error(app, "只能处理自己店铺的订单。");
        return NULL;
    }
    return order;
}

int merchant_accept(App *app, int order_id)
{
    Order *order = merchant_order(app, order_id);
    if (order == NULL) return 0;
    if (order->status != ORDER_PAID ||
        time(NULL) >= order->paid_at + TIMEOUT_ACCEPT) {
        app_set_error(app, "订单不在待接单期，或接单时限已过。");
        return 0;
    }
    consume_holds(app, order);
    order->accepted_at = time(NULL);
    order->status = ORDER_COOKING;
    order->version++;
    app_audit(app, app->current_user_id, order_id, "商家接单",
              "库存占用转为消耗");
    return app_save(app);
}

int merchant_reject(App *app, int order_id, const char *reason)
{
    Order *order = merchant_order(app, order_id);
    if (order == NULL) return 0;
    if (order->status != ORDER_PAID || !valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "只能拒绝待接单订单，且必须填写原因。");
        return 0;
    }
    return cancel_internal(app, order, app->current_user_id, reason, 0);
}

int merchant_ready(App *app, int order_id)
{
    Order *order = merchant_order(app, order_id);
    if (order == NULL) return 0;
    if (order->status != ORDER_COOKING) {
        app_set_error(app, "只有制作中的订单能标记出餐。");
        return 0;
    }
    order->ready_at = time(NULL);
    order->status = ORDER_READY;
    order->version++;
    app_audit(app, app->current_user_id, order_id, "确认出餐",
              "等待配送员接取和取餐");
    return app_save(app);
}

static Order *courier_order(App *app, int order_id, int require_owner)
{
    Order *order;
    if (!require_role(app, ROLE_COURIER)) return NULL;
    order = app_order(app, order_id);
    if (order == NULL ||
        (require_owner && order->courier_id != app->current_user_id)) {
        app_set_error(app, "订单不存在，或配送任务不属于当前账号。");
        return NULL;
    }
    return order;
}

int courier_take(App *app, int order_id)
{
    Order *order = courier_order(app, order_id, 0);
    if (order == NULL) return 0;
    if (order->status != ORDER_READY || order->courier_id != 0 ||
        time(NULL) >= order->ready_at + TIMEOUT_TAKE) {
        app_set_error(app, "任务不可接取，可能已被接走或已经到期。");
        return 0;
    }
    order->courier_id = app->current_user_id;
    order->taken_at = time(NULL);
    order->version++;
    app_audit(app, app->current_user_id, order_id, "接取任务",
              "接取后才可查看完整地址和电话");
    return app_save(app);
}

int courier_release(App *app, int order_id, const char *reason)
{
    Order *order = courier_order(app, order_id, 1);
    if (order == NULL) return 0;
    if (order->status != ORDER_READY ||
        !valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "取餐前才能退出任务，且需要填写原因。");
        return 0;
    }
    order->courier_id = 0;
    order->taken_at = 0;
    order->version++;
    app_audit(app, app->current_user_id, order_id, "退出任务", reason);
    return app_save(app);
}

int courier_pickup(App *app, int order_id)
{
    Order *order = courier_order(app, order_id, 1);
    if (order == NULL) return 0;
    if (order->status != ORDER_READY || order->taken_at == 0 ||
        time(NULL) >= order->taken_at + TIMEOUT_PICKUP) {
        app_set_error(app, "当前不能取餐，或取餐时限已过。");
        return 0;
    }
    order->picked_at = time(NULL);
    order->status = ORDER_DELIVERING;
    order->version++;
    app_audit(app, app->current_user_id, order_id, "确认取餐",
              "订单进入配送中");
    return app_save(app);
}

int courier_deliver(App *app, int order_id)
{
    Order *order = courier_order(app, order_id, 1);
    if (order == NULL) return 0;
    if (order->status != ORDER_DELIVERING ||
        time(NULL) >= order->picked_at + TIMEOUT_DELIVERY) {
        app_set_error(app, "当前不能确认送达，或配送时限已过。");
        return 0;
    }
    order->completed_at = time(NULL);
    order->status = ORDER_COMPLETED;
    order->version++;
    app_audit(app, app->current_user_id, order_id, "确认送达",
              "订单履约完成");
    return app_save(app);
}

int courier_exception(App *app, int order_id, const char *reason)
{
    Order *order = courier_order(app, order_id, 1);
    if (order == NULL) return 0;
    if ((order->status != ORDER_READY &&
         order->status != ORDER_DELIVERING) ||
        !valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "当前不能上报异常，或未填写原因。");
        return 0;
    }
    /* 先记录，管理员核实后再决定是否取消。 */
    app_audit(app, app->current_user_id, order_id, "配送异常", reason);
    return app_save(app);
}

int refund_apply(App *app, int order_id, const char *reason)
{
    Order *order;
    int id;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || order->customer_id != app->current_user_id) {
        app_set_error(app, "只能申请自己订单的售后退款。");
        return 0;
    }
    if (order->paid_at == 0 || order->refund_id != 0 ||
        (order->status != ORDER_COOKING &&
         order->status != ORDER_READY &&
         order->status != ORDER_DELIVERING &&
         order->status != ORDER_COMPLETED)) {
        app_set_error(app, "订单状态不支持新的退款申请。");
        return 0;
    }
    if (order->status == ORDER_COMPLETED &&
        time(NULL) >= order->completed_at + 86400) {
        app_set_error(app, "完成后 24 小时的申请期限已过。");
        return 0;
    }
    if (!valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "请填写退款原因。");
        return 0;
    }
    id = create_refund(app, order, app->current_user_id, reason, 0);
    if (!id || !app_save(app)) return 0;
    return id;
}

int refund_decide(App *app, int refund_id, int approve,
                  const char *response)
{
    Refund *refund;
    Order *order;
    User *actor = current_user(app);
    if (actor == NULL || (actor->role != ROLE_ADMIN &&
                          actor->role != ROLE_MERCHANT)) {
        app_set_error(app, "只有商家或管理员可以审核退款。");
        return 0;
    }
    refund = app_refund(app, refund_id);
    if (refund == NULL || refund->status != REFUND_APPLIED) {
        app_set_error(app, "退款单不存在或已经审核。");
        return 0;
    }
    order = app_order(app, refund->order_id);
    if (order == NULL) {
        app_set_error(app, "退款单找不到对应订单。");
        return 0;
    }
    if (actor->role == ROLE_MERCHANT &&
        (actor->store_id != order->store_id ||
         order->picked_at != 0)) {
        app_set_error(app, "商家只可审核本店取餐前的退款。");
        return 0;
    }
    if (!valid_text(response, TEXT_LEN)) {
        app_set_error(app, "请填写审核意见。");
        return 0;
    }
    refund->reviewer_id = actor->id;
    refund->reviewed_at = time(NULL);
    refund->status = approve ? REFUND_DONE : REFUND_REJECTED;
    app_copy(refund->response, sizeof(refund->response), response);
    if (approve && order->status != ORDER_COMPLETED &&
        order->status != ORDER_CANCELLED && order->status != ORDER_CLOSED) {
        release_holds(app, order);
        order->status = ORDER_CANCELLED;
        order->courier_id = 0;
        order->version++;
    }
    app_audit(app, actor->id, order->id,
              approve ? "批准退款" : "拒绝退款", response);
    return app_save(app);
}

int review_submit(App *app, int order_id, int rating,
                  const char *content)
{
    Review *review;
    Order *order;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || order->customer_id != app->current_user_id ||
        order->status != ORDER_COMPLETED) {
        app_set_error(app, "只有已完成的本人订单可以评价。");
        return 0;
    }
    if (rating < 1 || rating > 5 || !valid_text(content, TEXT_LEN) ||
        app_review_for_order(app, order_id) != NULL ||
        app->data.review_count == MAX_REVIEWS) {
        app_set_error(app, "评分或内容无效，或该订单已经评价。");
        return 0;
    }
    review = &app->data.reviews[app->data.review_count];
    memset(review, 0, sizeof(*review));
    review->id = app->data.review_count + 1;
    review->order_id = order_id;
    review->customer_id = app->current_user_id;
    review->rating = rating;
    review->created_at = time(NULL);
    app_copy(review->content, sizeof(review->content), content);
    app->data.review_count++;
    app_audit(app, app->current_user_id, order_id, "提交评价", content);
    return app_save(app);
}

int review_reply(App *app, int review_id, const char *reply)
{
    Review *review;
    Order *order;
    User *actor;
    if (!require_role(app, ROLE_MERCHANT)) return 0;
    if (review_id < 1 || review_id > app->data.review_count) {
        app_set_error(app, "评价不存在。");
        return 0;
    }
    review = &app->data.reviews[review_id - 1];
    order = app_order(app, review->order_id);
    actor = current_user(app);
    if (order == NULL || order->store_id != actor->store_id ||
        review->reply[0] != '\0' || !valid_text(reply, TEXT_LEN)) {
        app_set_error(app, "不能回复该评价，或已经回复过。");
        return 0;
    }
    app_copy(review->reply, sizeof(review->reply), reply);
    app_audit(app, actor->id, order->id, "回复评价", reply);
    return app_save(app);
}

int complaint_submit(App *app, int order_id, const char *content)
{
    Complaint *complaint;
    Order *order;
    int i;
    if (!require_role(app, ROLE_CUSTOMER)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || order->customer_id != app->current_user_id ||
        order->status != ORDER_COMPLETED ||
        time(NULL) >= order->completed_at + 7 * 86400) {
        app_set_error(app, "只有完成后 7 天内的本人订单可以投诉。");
        return 0;
    }
    if (!valid_text(content, TEXT_LEN) ||
        app->data.complaint_count == MAX_COMPLAINTS) {
        app_set_error(app, "请输入 1 至 255 字节的投诉内容。");
        return 0;
    }
    for (i = 0; i < app->data.complaint_count; ++i) {
        if (app->data.complaints[i].order_id == order_id) {
            app_set_error(app, "该订单已有投诉记录。");
            return 0;
        }
    }
    complaint = &app->data.complaints[app->data.complaint_count];
    memset(complaint, 0, sizeof(*complaint));
    complaint->id = app->data.complaint_count + 1;
    complaint->order_id = order_id;
    complaint->customer_id = app->current_user_id;
    complaint->created_at = time(NULL);
    app_copy(complaint->content, sizeof(complaint->content), content);
    app->data.complaint_count++;
    app_audit(app, app->current_user_id, order_id, "提交投诉", content);
    return app_save(app);
}

int complaint_handle(App *app, int complaint_id, const char *response)
{
    Complaint *complaint;
    if (!require_role(app, ROLE_ADMIN)) return 0;
    complaint = app_complaint(app, complaint_id);
    if (complaint == NULL || complaint->handled ||
        !valid_text(response, TEXT_LEN)) {
        app_set_error(app, "投诉不存在、已经处理，或处理意见为空。");
        return 0;
    }
    complaint->handled = 1;
    complaint->handler_id = app->current_user_id;
    app_copy(complaint->response, sizeof(complaint->response), response);
    app_audit(app, app->current_user_id, complaint->order_id,
              "处理投诉", response);
    return app_save(app);
}

int admin_resolve_exception(App *app, int order_id, int cancel,
                            const char *reason)
{
    Order *order;
    int i, found = 0, resolved = 0;
    if (!require_role(app, ROLE_ADMIN)) return 0;
    order = app_order(app, order_id);
    if (order == NULL || !valid_text(reason, TEXT_LEN)) {
        app_set_error(app, "订单不存在或未填写裁决理由。");
        return 0;
    }
    for (i = 0; i < app->data.audit_count; ++i) {
        Audit *entry = &app->data.audits[i];
        if (entry->order_id != order_id) continue;
        if (strcmp(entry->action, "配送异常") == 0) found = 1;
        if (strcmp(entry->action, "异常取消") == 0 ||
            strcmp(entry->action, "异常放行") == 0) resolved = 1;
    }
    if (!found || resolved || (order->status != ORDER_READY &&
                   order->status != ORDER_DELIVERING)) {
        app_set_error(app, "该订单没有待处理的配送异常。");
        return 0;
    }
    app_audit(app, app->current_user_id, order_id,
              cancel ? "异常取消" : "异常放行", reason);
    if (cancel) return cancel_internal(app, order,
                                      app->current_user_id, reason, 0);
    return app_save(app);
}

int app_tick(App *app, time_t now)
{
    int i, count = 0;
    for (i = 0; i < app->data.order_count; ++i) {
        Order *order = &app->data.orders[i];
        if (order->status == ORDER_PENDING &&
            now >= order->created_at + TIMEOUT_PAYMENT) {
            if (cancel_internal(app, order, 0, "15 分钟未付款", 1)) count++;
        } else if (order->status == ORDER_PAID &&
                   now >= order->paid_at + TIMEOUT_ACCEPT) {
            if (cancel_internal(app, order, 0, "5 分钟未接单", 0)) count++;
        } else if (order->status == ORDER_READY &&
                   order->courier_id == 0 &&
                   now >= order->ready_at + TIMEOUT_TAKE) {
            if (cancel_internal(app, order, 0, "10 分钟无人接取", 0)) count++;
        } else if (order->status == ORDER_READY &&
                   order->courier_id != 0 &&
                   now >= order->taken_at + TIMEOUT_PICKUP) {
            if (cancel_internal(app, order, 0, "15 分钟未取餐", 0)) count++;
        } else if (order->status == ORDER_DELIVERING &&
                   now >= order->picked_at + TIMEOUT_DELIVERY) {
            if (cancel_internal(app, order, 0, "60 分钟未送达", 0)) count++;
        }
    }
    return count;
}
