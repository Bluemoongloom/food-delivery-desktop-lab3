#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "model.h"

#define ID_NAV_BASE 100
#define ID_ACTION_BASE 200
#define ID_LIST 300
#define ID_TIMER 400
#define NAV_MAX 7
#define ACTION_MAX 8

typedef enum {
    VIEW_LOGIN,
    VIEW_DISHES,
    VIEW_CART,
    VIEW_ORDERS,
    VIEW_FEEDBACK,
    VIEW_MERCHANT_ORDERS,
    VIEW_MERCHANT_DISHES,
    VIEW_MERCHANT_REFUNDS,
    VIEW_MERCHANT_REVIEWS,
    VIEW_TASKS,
    VIEW_ADMIN_USERS,
    VIEW_ADMIN_REFUNDS,
    VIEW_ADMIN_COMPLAINTS,
    VIEW_ADMIN_EXCEPTIONS,
    VIEW_ADMIN_AUDIT,
    VIEW_ADMIN_STATS
} View;

typedef struct {
    HWND window;
    HWND header;
    HWND subtitle;
    HWND nav[NAV_MAX];
    HWND list;
    HWND detail;
    HWND label[4];
    HWND input[4];
    HWND action[ACTION_MAX];
    HWND status;
    HFONT font;
    HFONT title_font;
    HBRUSH background;
    HBRUSH sidebar;
    App *app;
    View view;
    View menu_views[NAV_MAX];
    int menu_count;
    int row_ids[1024];
    int row_count;
} Ui;

static Ui ui;

static void wide(const char *source, WCHAR *target, int capacity)
{
    if (source == NULL) source = "";
    if (MultiByteToWideChar(CP_UTF8, 0, source, -1,
                            target, capacity) == 0) {
        target[0] = L'\0';
    }
}

static void set_text(HWND control, const char *value)
{
    WCHAR buffer[2048];
    wide(value, buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    SetWindowTextW(control, buffer);
}

static void get_text(HWND control, char *buffer, int capacity)
{
    WCHAR wide_buffer[1024];
    GetWindowTextW(control, wide_buffer,
                   (int)(sizeof(wide_buffer) / sizeof(wide_buffer[0])));
    if (WideCharToMultiByte(CP_UTF8, 0, wide_buffer, -1,
                            buffer, capacity, NULL, NULL) == 0) {
        buffer[0] = '\0';
    }
}

static HWND make_control(const WCHAR *kind, const WCHAR *text,
                         DWORD style, int x, int y, int width, int height,
                         int id)
{
    HWND control = CreateWindowExW(0, kind, text,
                                  WS_CHILD | WS_VISIBLE | style,
                                  x, y, width, height, ui.window,
                                  (HMENU)(INT_PTR)id, GetModuleHandleW(NULL),
                                  NULL);
    SendMessageW(control, WM_SETFONT, (WPARAM)ui.font, TRUE);
    return control;
}

static void announce(const char *message)
{
    set_text(ui.status, message);
}

static void show_error(void)
{
    announce(ui.app->error[0] ? ui.app->error : "操作未完成。");
    MessageBeep(MB_ICONWARNING);
}

static int read_number(const char *text, int minimum, int maximum,
                       int *value)
{
    char message[TEXT_LEN];
    if (app_parse_int(text, minimum, maximum, value)) return 1;
    snprintf(message, sizeof(message), "请输入 %d 至 %d 之间的整数。",
             minimum, maximum);
    app_set_error(ui.app, message);
    show_error();
    return 0;
}

static void success(const char *message)
{
    announce(message);
    MessageBeep(MB_OK);
}

static int selected_id(void)
{
    int index = (int)SendMessageW(ui.list, LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index >= ui.row_count) {
        announce("请先在列表中选择一项。");
        return 0;
    }
    return ui.row_ids[index];
}

static void add_row(int id, const char *line)
{
    WCHAR buffer[512];
    if (ui.row_count >= 1024) return;
    wide(line, buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    SendMessageW(ui.list, LB_ADDSTRING, 0, (LPARAM)buffer);
    ui.row_ids[ui.row_count++] = id;
}

static void clear_rows(void)
{
    SendMessageW(ui.list, LB_RESETCONTENT, 0, 0);
    ui.row_count = 0;
    set_text(ui.detail, "在左侧列表选择一项后，可以查看详情。");
}

static void set_fields(const char *a, const char *b,
                       const char *c, const char *d)
{
    const char *names[4] = {a, b, c, d};
    int i;
    for (i = 0; i < 4; ++i) {
        ShowWindow(ui.label[i], names[i] ? SW_SHOW : SW_HIDE);
        ShowWindow(ui.input[i], names[i] ? SW_SHOW : SW_HIDE);
        if (names[i]) set_text(ui.label[i], names[i]);
        set_text(ui.input[i], "");
    }
    SendMessageW(ui.input[2], EM_SETPASSWORDCHAR,
                 ui.view == VIEW_ADMIN_USERS ? (WPARAM)L'●' : 0, 0);
    SendMessageW(ui.input[1], EM_SETPASSWORDCHAR,
                 ui.view == VIEW_LOGIN ? (WPARAM)L'●' : 0, 0);
}

static void set_actions(const char *const names[ACTION_MAX])
{
    int i;
    for (i = 0; i < ACTION_MAX; ++i) {
        ShowWindow(ui.action[i], names[i] ? SW_SHOW : SW_HIDE);
        if (names[i]) set_text(ui.action[i], names[i]);
    }
}

static void set_menu(void)
{
    User *user = app_user(ui.app, ui.app->current_user_id);
    int i;
    const char *names[NAV_MAX] = {NULL};
    ui.menu_count = 0;
    if (user == NULL) {
        names[0] = "登录 / 注册";
        ui.menu_views[0] = VIEW_LOGIN;
        ui.menu_count = 1;
    } else if (user->role == ROLE_CUSTOMER) {
        names[0] = "发现菜品"; ui.menu_views[0] = VIEW_DISHES;
        names[1] = "购物车"; ui.menu_views[1] = VIEW_CART;
        names[2] = "我的订单"; ui.menu_views[2] = VIEW_ORDERS;
        names[3] = "评价与投诉"; ui.menu_views[3] = VIEW_FEEDBACK;
        ui.menu_count = 4;
    } else if (user->role == ROLE_MERCHANT) {
        names[0] = "订单看板"; ui.menu_views[0] = VIEW_MERCHANT_ORDERS;
        names[1] = "菜品与库存"; ui.menu_views[1] = VIEW_MERCHANT_DISHES;
        names[2] = "退款审核"; ui.menu_views[2] = VIEW_MERCHANT_REFUNDS;
        names[3] = "评价回复"; ui.menu_views[3] = VIEW_MERCHANT_REVIEWS;
        ui.menu_count = 4;
    } else if (user->role == ROLE_COURIER) {
        names[0] = "配送任务"; ui.menu_views[0] = VIEW_TASKS;
        ui.menu_count = 1;
    } else {
        names[0] = "账号管理"; ui.menu_views[0] = VIEW_ADMIN_USERS;
        names[1] = "退款审核"; ui.menu_views[1] = VIEW_ADMIN_REFUNDS;
        names[2] = "投诉处理"; ui.menu_views[2] = VIEW_ADMIN_COMPLAINTS;
        names[3] = "配送异常"; ui.menu_views[3] = VIEW_ADMIN_EXCEPTIONS;
        names[4] = "操作记录"; ui.menu_views[4] = VIEW_ADMIN_AUDIT;
        names[5] = "经营统计"; ui.menu_views[5] = VIEW_ADMIN_STATS;
        ui.menu_count = 6;
    }
    for (i = 0; i < NAV_MAX; ++i) {
        ShowWindow(ui.nav[i], i < ui.menu_count ? SW_SHOW : SW_HIDE);
        if (i < ui.menu_count) set_text(ui.nav[i], names[i]);
    }
    ShowWindow(GetDlgItem(ui.window, 500),
               user == NULL ? SW_HIDE : SW_SHOW);
}

static int can_see_order(const Order *order)
{
    User *user = app_user(ui.app, ui.app->current_user_id);
    if (user == NULL) return 0;
    if (user->role == ROLE_ADMIN) return 1;
    if (user->role == ROLE_CUSTOMER) return order->customer_id == user->id;
    if (user->role == ROLE_MERCHANT) return order->store_id == user->store_id;
    if (user->role == ROLE_COURIER)
        return order->courier_id == user->id ||
               (order->status == ORDER_READY && order->courier_id == 0);
    return 0;
}

static void order_detail(Order *order)
{
    char buffer[2048], amount[64], created[64], line[256];
    int i;
    User *user = app_user(ui.app, ui.app->current_user_id);
    format_money(order->total_fen, amount, sizeof(amount));
    format_time(order->created_at, created, sizeof(created));
    snprintf(buffer, sizeof(buffer),
             "订单 #%d\r\n状态：%s\r\n下单时间：%s\r\n总额：%s\r\n"
             "商品 %d 分 + 包装 %d 分 + 配送 %d 分\r\n\r\n菜品：\r\n",
             order->id, order_status_name(order->status), created, amount,
             order->food_fen, order->packaging_fen, order->delivery_fen);
    for (i = 0; i < ui.app->data.item_count; ++i) {
        OrderItem *item = &ui.app->data.items[i];
        if (item->order_id != order->id) continue;
        snprintf(line, sizeof(line), "  %s × %d   %d 分/份\r\n",
                 item->dish_name, item->quantity, item->unit_price_fen);
        strncat(buffer, line, sizeof(buffer) - strlen(buffer) - 1);
    }
    if (user != NULL && (user->role != ROLE_COURIER ||
                         order->courier_id == user->id)) {
        snprintf(line, sizeof(line), "\r\n配送：%s / %s / %s\r\n",
                 order->region, order->address, order->phone);
    } else {
        snprintf(line, sizeof(line),
                 "\r\n配送：%s，接取后可见详细地址\r\n", order->region);
    }
    strncat(buffer, line, sizeof(buffer) - strlen(buffer) - 1);
    if (order->refund_id) {
        Refund *refund = app_refund(ui.app, order->refund_id);
        if (refund != NULL) {
            snprintf(line, sizeof(line), "退款：%s；原因：%s\r\n",
                     refund_status_name(refund->status), refund->reason);
            strncat(buffer, line, sizeof(buffer) - strlen(buffer) - 1);
        }
    }
    if (order->payment_unknown)
        strncat(buffer, "支付结果未知，请查询后再处理。\r\n",
                sizeof(buffer) - strlen(buffer) - 1);
    set_text(ui.detail, buffer);
}

static void refresh_detail(void)
{
    char buffer[2048], amount[64], stamp[64];
    int id = selected_id();
    if (!id) return;
    if (ui.view == VIEW_DISHES || ui.view == VIEW_MERCHANT_DISHES) {
        Dish *dish = app_dish(ui.app, id);
        Store *store = dish ? app_store(ui.app, dish->store_id) : NULL;
        if (dish == NULL) return;
        format_money(dish->price_fen, amount, sizeof(amount));
        snprintf(buffer, sizeof(buffer),
                 "%s\r\n分类：%s\r\n价格：%s\r\n包装费：%d 分\r\n"
                 "可售：%d；占用：%d\r\n店铺：%s\r\n状态：%s",
                 dish->name, dish->category, amount, dish->packaging_fen,
                 dish->available, dish->reserved,
                 store ? store->name : "未知",
                 dish->on_shelf ? "上架" : "下架");
        set_text(ui.detail, buffer);
    } else if (ui.view == VIEW_CART) {
        Dish *dish = app_dish(ui.app, id);
        int i;
        if (dish == NULL) return;
        for (i = 0; i < ui.app->cart.count; ++i) {
            if (ui.app->cart.lines[i].dish_id == id) {
                snprintf(buffer, sizeof(buffer), "%s\r\n数量：%d\r\n"
                         "输入 0 可以从购物车移除。",
                         dish->name, ui.app->cart.lines[i].quantity);
                set_text(ui.detail, buffer);
                break;
            }
        }
    } else if (ui.view == VIEW_ORDERS ||
               ui.view == VIEW_MERCHANT_ORDERS || ui.view == VIEW_TASKS ||
               ui.view == VIEW_ADMIN_EXCEPTIONS) {
        Order *order = app_order(ui.app, id);
        if (order != NULL && can_see_order(order)) order_detail(order);
    } else if (ui.view == VIEW_MERCHANT_REFUNDS ||
               ui.view == VIEW_ADMIN_REFUNDS) {
        Refund *refund = app_refund(ui.app, id);
        if (refund == NULL) return;
        format_money(refund->amount_fen, amount, sizeof(amount));
        snprintf(buffer, sizeof(buffer),
                 "退款单 #%d / 订单 #%d\r\n金额：%s\r\n状态：%s\r\n"
                 "申请原因：%s\r\n审核意见：%s",
                 id, refund->order_id, amount,
                 refund_status_name(refund->status), refund->reason,
                 refund->response[0] ? refund->response : "尚未审核");
        set_text(ui.detail, buffer);
    } else if (ui.view == VIEW_MERCHANT_REVIEWS ||
               ui.view == VIEW_FEEDBACK) {
        Review *review = &ui.app->data.reviews[id - 1];
        snprintf(buffer, sizeof(buffer),
                 "订单 #%d\r\n%d 星\r\n评价：%s\r\n商家回复：%s",
                 review->order_id, review->rating, review->content,
                 review->reply[0] ? review->reply : "尚未回复");
        set_text(ui.detail, buffer);
    } else if (ui.view == VIEW_ADMIN_USERS) {
        User *user = app_user(ui.app, id);
        if (user == NULL) return;
        snprintf(buffer, sizeof(buffer),
                 "账号 #%d\r\n用户名：%s\r\n角色：%s\r\n电话：%s\r\n"
                 "状态：%s\r\n店铺编号：%d",
                 id, user->name, role_name(user->role), user->phone,
                 user->active ? "启用" : "停用", user->store_id);
        set_text(ui.detail, buffer);
    } else if (ui.view == VIEW_ADMIN_COMPLAINTS) {
        Complaint *complaint = app_complaint(ui.app, id);
        if (complaint == NULL) return;
        snprintf(buffer, sizeof(buffer),
                 "投诉 #%d / 订单 #%d\r\n内容：%s\r\n处理：%s",
                 id, complaint->order_id, complaint->content,
                 complaint->handled ? complaint->response : "待处理");
        set_text(ui.detail, buffer);
    } else if (ui.view == VIEW_ADMIN_AUDIT) {
        Audit *audit = &ui.app->data.audits[id - 1];
        format_time(audit->at, stamp, sizeof(stamp));
        snprintf(buffer, sizeof(buffer),
                 "时间：%s\r\n操作：%s\r\n账号：%d\r\n订单：%d\r\n详情：%s",
                 stamp, audit->action, audit->actor_id,
                 audit->order_id, audit->detail);
        set_text(ui.detail, buffer);
    }
}

static void populate_dishes(int merchant_only)
{
    int i;
    char line[256], money[64];
    User *user = app_user(ui.app, ui.app->current_user_id);
    char keyword[TEXT_LEN];
    get_text(ui.input[1], keyword, sizeof(keyword));
    for (i = 0; i < ui.app->data.dish_count; ++i) {
        Dish *dish = &ui.app->data.dishes[i];
        Store *store = app_store(ui.app, dish->store_id);
        if (merchant_only && dish->store_id != user->store_id) continue;
        if (!merchant_only && keyword[0] != '\0' &&
            strstr(dish->name, keyword) == NULL &&
            strstr(dish->category, keyword) == NULL) continue;
        format_money(dish->price_fen, money, sizeof(money));
        snprintf(line, sizeof(line), "#%d  %s  |  %s  |  余 %d%s",
                 dish->id, dish->name, money, dish->available,
                 store != NULL && !store->open ? "  [休息]" : "");
        add_row(dish->id, line);
    }
}

static void populate_orders(int mode)
{
    int i;
    char line[256], money[64];
    User *user = app_user(ui.app, ui.app->current_user_id);
    for (i = ui.app->data.order_count - 1; i >= 0; --i) {
        Order *order = &ui.app->data.orders[i];
        if (mode == 0 && order->customer_id != user->id) continue;
        if (mode == 1 && order->store_id != user->store_id) continue;
        if (mode == 2 && order->courier_id != user->id &&
            !(order->status == ORDER_READY && order->courier_id == 0))
            continue;
        format_money(order->total_fen, money, sizeof(money));
        snprintf(line, sizeof(line), "#%d  %-18s  %s",
                 order->id, order_status_name(order->status), money);
        add_row(order->id, line);
    }
}

static void populate_refunds(int merchant_only)
{
    int i;
    char line[256];
    User *user = app_user(ui.app, ui.app->current_user_id);
    for (i = ui.app->data.refund_count - 1; i >= 0; --i) {
        Refund *refund = &ui.app->data.refunds[i];
        Order *order = app_order(ui.app, refund->order_id);
        if (merchant_only && (order == NULL ||
                              order->store_id != user->store_id ||
                              order->picked_at != 0)) continue;
        snprintf(line, sizeof(line), "退款 #%d / 订单 #%d  %s",
                 refund->id, refund->order_id,
                 refund_status_name(refund->status));
        add_row(refund->id, line);
    }
}

static void show_view(View view)
{
    static const char *const login_actions[ACTION_MAX] =
        {"登录", "注册顾客", NULL};
    static const char *const dish_actions[ACTION_MAX] =
        {"加入购物车", "按关键词筛选", NULL};
    static const char *const cart_actions[ACTION_MAX] =
        {"修改数量", "提交订单", "清空购物车", NULL};
    static const char *const order_actions[ACTION_MAX] =
        {"模拟支付成功", "模拟支付失败", "支付结果未知", "取消订单",
         "申请退款", "提交评价", "提交投诉", NULL};
    static const char *const merchant_order_actions[ACTION_MAX] =
        {"接单", "拒单", "确认出餐", NULL};
    static const char *const merchant_dish_actions[ACTION_MAX] =
        {"调整可售库存", "暂停营业", "恢复营业", NULL};
    static const char *const refund_actions[ACTION_MAX] =
        {"批准退款", "拒绝退款", NULL};
    static const char *const reply_actions[ACTION_MAX] =
        {"回复评价", NULL};
    static const char *const courier_actions[ACTION_MAX] =
        {"接取任务", "退出任务", "确认取餐", "确认送达", "上报异常", NULL};
    static const char *const user_actions[ACTION_MAX] =
        {"开通商家", "开通配送员", "启用所选账号", "停用所选账号", NULL};
    static const char *const complaint_actions[ACTION_MAX] =
        {"处理投诉", NULL};
    static const char *const exception_actions[ACTION_MAX] =
        {"核实后继续配送", "确认无法交付并取消", NULL};
    static const char *const empty_actions[ACTION_MAX] = {NULL};
    int i, food, packaging, delivery, completed = 0;
    int gross = 0, refunds = 0;
    char line[512], amount[64];
    User *user;
    ui.view = view;
    user = app_user(ui.app, ui.app->current_user_id);
    set_menu();
    clear_rows();
    switch (view) {
    case VIEW_LOGIN:
        set_text(ui.subtitle, "登录后进入对应角色的桌面工作台");
        set_fields("用户名", "密码", "电话（注册时填写）", NULL);
        SendMessageW(ui.input[1], EM_SETPASSWORDCHAR, (WPARAM)L'●', 0);
        set_actions(login_actions);
        add_row(0, "演示账号：admin / merchant / courier / customer");
        add_row(0, "演示密码：123456（首次运行生成）");
        set_text(ui.detail, "外卖点餐与配送系统\r\n\r\n"
                 "四类角色共用同一桌面程序。\r\n"
                 "数据保存在本机 data 目录，重启后可继续操作。\r\n\r\n"
                 "演示支付不会接入真实支付渠道。");
        break;
    case VIEW_DISHES:
        set_text(ui.subtitle, "发现菜品 · 可按名称或分类筛选");
        set_fields("数量（默认 1）", "关键词", NULL, NULL);
        set_actions(dish_actions);
        populate_dishes(0);
        break;
    case VIEW_CART:
        set_text(ui.subtitle, "单店购物车 · 提交前再次核对价格和库存");
        set_fields("所选菜品数量（0 移除）", "配送区域",
                   "详细地址", "联系电话");
        set_actions(cart_actions);
        for (i = 0; i < ui.app->cart.count; ++i) {
            CartLine *cart_line = &ui.app->cart.lines[i];
            Dish *dish = app_dish(ui.app, cart_line->dish_id);
            if (dish == NULL) continue;
            snprintf(line, sizeof(line), "%s  × %d",
                     dish->name, cart_line->quantity);
            add_row(dish->id, line);
        }
        if (cart_totals(ui.app, &food, &packaging, &delivery)) {
            format_money(food + packaging + delivery, amount, sizeof(amount));
            snprintf(line, sizeof(line),
                     "商品：%d 分\r\n包装：%d 分\r\n配送：%d 分\r\n"
                     "合计：%s\r\n\r\n店铺服务区域：校园东区\r\n"
                     "购物车不锁库存，提交时才确认。",
                     food, packaging, delivery, amount);
            set_text(ui.detail, line);
            set_text(ui.input[1], "校园东区");
            if (user != NULL) set_text(ui.input[3], user->phone);
        } else {
            set_text(ui.detail, "购物车还是空的，请先选择菜品。");
        }
        break;
    case VIEW_ORDERS:
        set_text(ui.subtitle, "我的订单 · 状态与退款进度分开显示");
        set_fields("原因或评价内容", "评分（1-5）", NULL, NULL);
        set_actions(order_actions);
        populate_orders(0);
        break;
    case VIEW_FEEDBACK:
        set_text(ui.subtitle, "已提交的评价与商家回复");
        set_fields(NULL, NULL, NULL, NULL);
        set_actions(empty_actions);
        for (i = ui.app->data.review_count - 1; i >= 0; --i) {
            Review *review = &ui.app->data.reviews[i];
            if (review->customer_id != user->id) continue;
            snprintf(line, sizeof(line), "订单 #%d  %d 星  %s",
                     review->order_id, review->rating, review->content);
            add_row(review->id, line);
        }
        break;
    case VIEW_MERCHANT_ORDERS:
        set_text(ui.subtitle, "本店订单 · 接单后占用转为消耗");
        set_fields("拒单原因", NULL, NULL, NULL);
        set_actions(merchant_order_actions);
        populate_orders(1);
        break;
    case VIEW_MERCHANT_DISHES:
        set_text(ui.subtitle, "本店菜品 · 库存调整需要填写原因");
        set_fields("调整后的可售库存", "调整原因", NULL, NULL);
        set_actions(merchant_dish_actions);
        populate_dishes(1);
        break;
    case VIEW_MERCHANT_REFUNDS:
        set_text(ui.subtitle, "取餐前退款由商家审核");
        set_fields("审核意见", NULL, NULL, NULL);
        set_actions(refund_actions);
        populate_refunds(1);
        break;
    case VIEW_MERCHANT_REVIEWS:
        set_text(ui.subtitle, "顾客评价 · 每条评价只回复一次");
        set_fields("回复内容", NULL, NULL, NULL);
        set_actions(reply_actions);
        for (i = ui.app->data.review_count - 1; i >= 0; --i) {
            Review *review = &ui.app->data.reviews[i];
            Order *order = app_order(ui.app, review->order_id);
            if (order == NULL || order->store_id != user->store_id) continue;
            snprintf(line, sizeof(line), "评价 #%d / 订单 #%d  %d 星",
                     review->id, review->order_id, review->rating);
            add_row(review->id, line);
        }
        break;
    case VIEW_TASKS:
        set_text(ui.subtitle, "配送任务 · 接取前隐藏详细地址");
        set_fields("退出或异常原因", NULL, NULL, NULL);
        set_actions(courier_actions);
        populate_orders(2);
        break;
    case VIEW_ADMIN_USERS:
        set_text(ui.subtitle, "开通和停用商家、配送员账号");
        set_fields("新用户名", "电话", "密码", "店铺编号（商家填 1）");
        SendMessageW(ui.input[2], EM_SETPASSWORDCHAR, (WPARAM)L'●', 0);
        set_actions(user_actions);
        for (i = 0; i < ui.app->data.user_count; ++i) {
            User *account = &ui.app->data.users[i];
            snprintf(line, sizeof(line), "#%d  %s  %s  [%s]",
                     account->id, account->name,
                     role_name(account->role),
                     account->active ? "启用" : "停用");
            add_row(account->id, line);
        }
        break;
    case VIEW_ADMIN_REFUNDS:
        set_text(ui.subtitle, "平台售后审核 · 取餐后由管理员处理");
        set_fields("审核意见", NULL, NULL, NULL);
        set_actions(refund_actions);
        populate_refunds(0);
        break;
    case VIEW_ADMIN_COMPLAINTS:
        set_text(ui.subtitle, "投诉处理记录");
        set_fields("处理意见", NULL, NULL, NULL);
        set_actions(complaint_actions);
        for (i = ui.app->data.complaint_count - 1; i >= 0; --i) {
            Complaint *complaint = &ui.app->data.complaints[i];
            snprintf(line, sizeof(line), "投诉 #%d / 订单 #%d  [%s]",
                     complaint->id, complaint->order_id,
                     complaint->handled ? "已处理" : "待处理");
            add_row(complaint->id, line);
        }
        break;
    case VIEW_ADMIN_EXCEPTIONS:
        set_text(ui.subtitle, "配送异常 · 核实后放行或取消");
        set_fields("核实意见", NULL, NULL, NULL);
        set_actions(exception_actions);
        for (i = ui.app->data.order_count - 1; i >= 0; --i) {
            Order *order = &ui.app->data.orders[i];
            int j, found = 0, resolved = 0;
            for (j = 0; j < ui.app->data.audit_count; ++j) {
                Audit *audit = &ui.app->data.audits[j];
                if (audit->order_id != order->id) continue;
                if (strcmp(audit->action, "配送异常") == 0) found = 1;
                if (strcmp(audit->action, "异常取消") == 0 ||
                    strcmp(audit->action, "异常放行") == 0) resolved = 1;
            }
            if (!found || resolved) continue;
            if (order->status != ORDER_READY &&
                order->status != ORDER_DELIVERING) continue;
            snprintf(line, sizeof(line), "订单 #%d  %s  [待核实]",
                     order->id, order_status_name(order->status));
            add_row(order->id, line);
        }
        break;
    case VIEW_ADMIN_AUDIT:
        set_text(ui.subtitle, "操作审计 · 最新记录在前");
        set_fields(NULL, NULL, NULL, NULL);
        set_actions(empty_actions);
        for (i = ui.app->data.audit_count - 1; i >= 0; --i) {
            Audit *audit = &ui.app->data.audits[i];
            snprintf(line, sizeof(line), "#%d  %-12s  账号 %d / 订单 %d",
                     i + 1, audit->action, audit->actor_id, audit->order_id);
            add_row(i + 1, line);
        }
        break;
    case VIEW_ADMIN_STATS:
        set_text(ui.subtitle, "本机演示数据汇总");
        set_fields(NULL, NULL, NULL, NULL);
        set_actions(empty_actions);
        for (i = 0; i < ui.app->data.order_count; ++i) {
            Order *order = &ui.app->data.orders[i];
            if (order->status == ORDER_COMPLETED) {
                completed++;
                gross += order->total_fen;
            }
        }
        for (i = 0; i < ui.app->data.refund_count; ++i) {
            Refund *refund = &ui.app->data.refunds[i];
            if (refund->status == REFUND_DONE) refunds += refund->amount_fen;
        }
        snprintf(line, sizeof(line),
                 "订单总数：%d\r\n完成订单：%d\r\n完成订单金额：%d 分\r\n"
                 "已退款金额：%d 分\r\n评价数量：%d\r\n投诉数量：%d\r\n"
                 "\r\n统计口径：本机当前演示数据，金额单位为分。",
                 ui.app->data.order_count, completed, gross, refunds,
                 ui.app->data.review_count, ui.app->data.complaint_count);
        set_text(ui.detail, line);
        break;
    }
    InvalidateRect(ui.window, NULL, TRUE);
}

static void process_action(int action)
{
    char a[TEXT_LEN], b[TEXT_LEN], c[TEXT_LEN], d[TEXT_LEN];
    char request[NAME_LEN];
    int id = 0, result = 0, number;
    User *user = app_user(ui.app, ui.app->current_user_id);
    get_text(ui.input[0], a, sizeof(a));
    get_text(ui.input[1], b, sizeof(b));
    get_text(ui.input[2], c, sizeof(c));
    get_text(ui.input[3], d, sizeof(d));
    if (ui.view != VIEW_LOGIN && ui.view != VIEW_CART &&
        ui.view != VIEW_ADMIN_USERS &&
        !(ui.view == VIEW_MERCHANT_DISHES && action > 0))
        id = selected_id();
    if (ui.view == VIEW_LOGIN) {
        if (action == 0) {
            result = auth_login(ui.app, a, b);
            if (result) {
                set_menu();
                show_view(ui.menu_views[0]);
                success("登录成功。左侧可切换工作区。");
                return;
            }
        } else if (action == 1) {
            result = auth_register(ui.app, a, c, b);
            if (result) success("注册成功，请使用新账号登录。");
        }
    } else if (ui.view == VIEW_DISHES) {
        if (action == 0 && id) {
            if (a[0] && !read_number(a, 1, 99, &number)) return;
            result = cart_add(ui.app, id, a[0] ? number : 1);
        }
        if (action == 1) {
            clear_rows();
            populate_dishes(0);
            success("筛选结果已更新。");
            return;
        }
    } else if (ui.view == VIEW_CART) {
        if (action == 0 && (id = selected_id())) {
            if (!read_number(a, 0, 99, &number)) return;
            result = cart_change(ui.app, id, number);
        }
        if (action == 1) {
            snprintf(request, sizeof(request), "%ld-%d-%d",
                     (long)time(NULL), ui.app->current_user_id,
                     ui.app->data.order_count + 1);
            result = order_place(ui.app, request, b, c, d, "");
            if (result) {
                show_view(VIEW_ORDERS);
                success("订单已提交，可在我的订单中模拟支付。");
                return;
            }
        }
        if (action == 2) {
            cart_clear(ui.app);
            show_view(VIEW_CART);
            success("购物车已清空。");
            return;
        }
    } else if (ui.view == VIEW_ORDERS && id) {
        if (action <= 2) result = order_pay(ui.app, id, 1 - action);
        if (action == 3) result = order_cancel(ui.app, id, a);
        if (action == 4) result = refund_apply(ui.app, id, a);
        if (action == 5) {
            if (!read_number(b, 1, 5, &number)) return;
            result = review_submit(ui.app, id, number, a);
        }
        if (action == 6) result = complaint_submit(ui.app, id, a);
    } else if (ui.view == VIEW_MERCHANT_ORDERS && id) {
        if (action == 0) result = merchant_accept(ui.app, id);
        if (action == 1) result = merchant_reject(ui.app, id, a);
        if (action == 2) result = merchant_ready(ui.app, id);
    } else if (ui.view == VIEW_MERCHANT_DISHES) {
        if (action == 0 && (id = selected_id())) {
            if (!read_number(a, 0, 999, &number)) return;
            result = merchant_set_dish_stock(ui.app, id, number, b);
        }
        if (action == 1 || action == 2)
            result = merchant_set_store_open(ui.app, user->store_id,
                                             action == 2);
    } else if ((ui.view == VIEW_MERCHANT_REFUNDS ||
                ui.view == VIEW_ADMIN_REFUNDS) && id) {
        result = refund_decide(ui.app, id, action == 0, a);
    } else if (ui.view == VIEW_MERCHANT_REVIEWS && id) {
        result = review_reply(ui.app, id, a);
    } else if (ui.view == VIEW_TASKS && id) {
        if (action == 0) result = courier_take(ui.app, id);
        if (action == 1) result = courier_release(ui.app, id, a);
        if (action == 2) result = courier_pickup(ui.app, id);
        if (action == 3) result = courier_deliver(ui.app, id);
        if (action == 4) result = courier_exception(ui.app, id, a);
    } else if (ui.view == VIEW_ADMIN_USERS) {
        if (action == 0 || action == 1) {
            if (action == 0 && !read_number(d, 1, MAX_STORES,
                                            &number)) return;
            result = admin_create_user(ui.app,
                     action == 0 ? ROLE_MERCHANT : ROLE_COURIER,
                     a, b, c, action == 0 ? number : 0);
        }
        if (action == 2 || action == 3) {
            id = selected_id();
            if (id) result = admin_set_user_active(ui.app, id,
                                                    action == 2);
        }
    } else if (ui.view == VIEW_ADMIN_COMPLAINTS && id) {
        result = complaint_handle(ui.app, id, a);
    } else if (ui.view == VIEW_ADMIN_EXCEPTIONS && id) {
        result = admin_resolve_exception(ui.app, id, action == 1, a);
    }
    if (result) {
        View view = ui.view;
        show_view(view);
        success("操作已保存，列表已刷新。");
    } else {
        show_error();
    }
}

static void logout(void)
{
    if (ui.app->current_user_id == 0) return;
    auth_logout(ui.app);
    show_view(VIEW_LOGIN);
    success("已退出当前账号。");
}

static void create_controls(void)
{
    int i;
    ui.font = CreateFontW(-19, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          DEFAULT_PITCH, L"Microsoft YaHei UI");
    ui.title_font = CreateFontW(-32, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH, L"Microsoft YaHei UI");
    ui.background = CreateSolidBrush(RGB(247, 248, 251));
    ui.sidebar = CreateSolidBrush(RGB(43, 43, 77));
    ui.header = make_control(L"STATIC", L"一餐不误 · 桌面工作台",
                             SS_LEFT, 255, 20, 720, 52, 1);
    SendMessageW(ui.header, WM_SETFONT, (WPARAM)ui.title_font, TRUE);
    ui.subtitle = make_control(L"STATIC", L"", SS_LEFT,
                               255, 82, 900, 28, 2);
    make_control(L"BUTTON", L"退出登录", BS_PUSHBUTTON,
                 1050, 28, 140, 38, 500);
    for (i = 0; i < NAV_MAX; ++i) {
        ui.nav[i] = make_control(L"BUTTON", L"", BS_PUSHBUTTON,
                                 25, 130 + i * 58, 190, 43,
                                 ID_NAV_BASE + i);
    }
    ui.list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                              WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                              LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                              255, 130, 495, 480, ui.window,
                              (HMENU)(INT_PTR)ID_LIST,
                              GetModuleHandleW(NULL), NULL);
    SendMessageW(ui.list, WM_SETFONT, (WPARAM)ui.font, TRUE);
    ui.detail = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | ES_MULTILINE |
                                ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
                                775, 130, 415, 235, ui.window,
                                (HMENU)(INT_PTR)301,
                                GetModuleHandleW(NULL), NULL);
    SendMessageW(ui.detail, WM_SETFONT, (WPARAM)ui.font, TRUE);
    for (i = 0; i < 4; ++i) {
        ui.label[i] = make_control(L"STATIC", L"", SS_LEFT,
                                   775, 380 + i * 57, 405, 23,
                                   310 + i);
        ui.input[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      775, 402 + i * 57, 415, 31,
                                      ui.window, (HMENU)(INT_PTR)(320 + i),
                                      GetModuleHandleW(NULL), NULL);
        SendMessageW(ui.input[i], WM_SETFONT, (WPARAM)ui.font, TRUE);
        SendMessageW(ui.input[i], EM_LIMITTEXT, 200, 0);
    }
    for (i = 0; i < ACTION_MAX; ++i) {
        ui.action[i] = make_control(L"BUTTON", L"", BS_PUSHBUTTON,
                                   255 + (i % 4) * 237,
                                   640 + (i / 4) * 54,
                                   223, 40, ID_ACTION_BASE + i);
    }
    ui.status = make_control(L"STATIC", L"就绪。", SS_LEFT,
                             255, 765, 925, 30, 600);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message,
                                    WPARAM wparam, LPARAM lparam)
{
    int id;
    switch (message) {
    case WM_CREATE:
        ui.window = window;
        create_controls();
        show_view(VIEW_LOGIN);
        SetTimer(window, ID_TIMER, 10000, NULL);
        return 0;
    case WM_COMMAND:
        id = LOWORD(wparam);
        if (id >= ID_NAV_BASE && id < ID_NAV_BASE + NAV_MAX) {
            int index = id - ID_NAV_BASE;
            if (index < ui.menu_count) show_view(ui.menu_views[index]);
            return 0;
        }
        if (id >= ID_ACTION_BASE && id < ID_ACTION_BASE + ACTION_MAX) {
            process_action(id - ID_ACTION_BASE);
            return 0;
        }
        if (id == ID_LIST && HIWORD(wparam) == LBN_SELCHANGE) {
            refresh_detail();
            return 0;
        }
        if (id == 500) {
            logout();
            return 0;
        }
        break;
    case WM_TIMER:
        if (wparam == ID_TIMER && app_tick(ui.app, time(NULL)) > 0) {
            View view = ui.view;
            show_view(view);
            announce("有订单达到时限，已自动处理并刷新。");
        }
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wparam, RGB(247, 248, 251));
        SetTextColor((HDC)wparam, RGB(43, 43, 77));
        return (LRESULT)ui.background;
    case WM_ERASEBKGND: {
        RECT area;
        RECT side;
        GetClientRect(window, &area);
        FillRect((HDC)wparam, &area, ui.background);
        side = area;
        side.right = 235;
        FillRect((HDC)wparam, &side, ui.sidebar);
        return 1;
    }
    case WM_DESTROY:
        KillTimer(window, ID_TIMER);
        DeleteObject(ui.font);
        DeleteObject(ui.title_font);
        DeleteObject(ui.background);
        DeleteObject(ui.sidebar);
        free(ui.app);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous,
                   LPSTR command, int show)
{
    WNDCLASSW window_class;
    HWND window;
    MSG message;
    int loaded;
    (void)previous;
    (void)command;
    memset(&ui, 0, sizeof(ui));
    ui.app = (App *)calloc(1, sizeof(App));
    if (ui.app == NULL) {
        MessageBoxW(NULL, L"内存不足，程序无法启动。",
                    L"一餐不误", MB_ICONERROR);
        return 1;
    }
    CreateDirectoryW(L"data", NULL);
    app_init(ui.app, "data/app.dat");
    loaded = app_load(ui.app);
    if (loaded < 0) {
        WCHAR error[256];
        wide(ui.app->error, error, 256);
        MessageBoxW(NULL, error, L"数据文件错误", MB_ICONERROR);
        free(ui.app);
        return 1;
    }
    if (loaded == 0) app_seed(ui.app);
    app_tick(ui.app, time(NULL));
    memset(&window_class, 0, sizeof(window_class));
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = L"YiCanBuWuDesktop";
    window_class.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    window_class.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    window_class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&window_class)) {
        free(ui.app);
        return 1;
    }
    window = CreateWindowExW(0, window_class.lpszClassName,
                             L"一餐不误 · 外卖点餐与配送系统",
                             WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME &
                             ~WS_MAXIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1240, 855,
                             NULL, NULL, instance, NULL);
    if (window == NULL) {
        free(ui.app);
        return 1;
    }
    ShowWindow(window, show);
    UpdateWindow(window);
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return (int)message.wParam;
}
