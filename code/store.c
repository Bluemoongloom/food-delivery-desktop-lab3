#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <stdint.h>
#include "model.h"

#define FILE_MAGIC 0x5949434eU
#define FILE_VERSION 1U

void app_copy(char *target, size_t capacity, const char *source)
{
    if (target == NULL || capacity == 0) return;
    if (source == NULL) source = "";
    snprintf(target, capacity, "%s", source);
}

int app_parse_int(const char *text, int minimum, int maximum, int *value)
{
    char *end;
    long parsed;
    if (text == NULL || *text == '\0' || value == NULL ||
        minimum > maximum || isspace((unsigned char)*text)) return 0;
    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed < minimum || parsed > maximum) return 0;
    *value = (int)parsed;
    return 1;
}

void app_set_error(App *app, const char *message)
{
    if (app != NULL) app_copy(app->error, sizeof(app->error), message);
}

void app_init(App *app, const char *data_path)
{
    memset(app, 0, sizeof(*app));
    app_copy(app->data_path, sizeof(app->data_path), data_path);
    app->data.magic = FILE_MAGIC;
    app->data.version = FILE_VERSION;
}

static int count_in_range(int value, int max)
{
    return value >= 0 && value <= max;
}

static int has_terminator(const char *text, size_t size)
{
    return memchr(text, '\0', size) != NULL;
}

int app_valid_state(const AppState *state)
{
    int i;
    int64_t held[MAX_DISHES] = {0};
    if (state == NULL) return 0;
    if (state->magic != FILE_MAGIC || state->version != FILE_VERSION) return 0;
    if (!count_in_range(state->user_count, MAX_USERS) ||
        !count_in_range(state->store_count, MAX_STORES) ||
        !count_in_range(state->dish_count, MAX_DISHES) ||
        !count_in_range(state->order_count, MAX_ORDERS) ||
        !count_in_range(state->item_count, MAX_ITEMS) ||
        !count_in_range(state->refund_count, MAX_REFUNDS) ||
        !count_in_range(state->review_count, MAX_REVIEWS) ||
        !count_in_range(state->complaint_count, MAX_COMPLAINTS) ||
        !count_in_range(state->audit_count, MAX_AUDITS)) return 0;
    for (i = 0; i < state->user_count; ++i) {
        if (state->users[i].id != i + 1 ||
            state->users[i].role < ROLE_CUSTOMER ||
            state->users[i].role > ROLE_ADMIN ||
            !has_terminator(state->users[i].name, NAME_LEN) ||
            !has_terminator(state->users[i].phone, PHONE_LEN) ||
            !has_terminator(state->users[i].salt,
                            sizeof(state->users[i].salt)) ||
            !has_terminator(state->users[i].password_hash,
                            sizeof(state->users[i].password_hash))) return 0;
    }
    for (i = 0; i < state->store_count; ++i) {
        if (state->stores[i].id != i + 1 ||
            state->stores[i].merchant_id < 1 ||
            state->stores[i].merchant_id > state->user_count ||
            !has_terminator(state->stores[i].name, NAME_LEN) ||
            !has_terminator(state->stores[i].region, NAME_LEN)) return 0;
    }
    for (i = 0; i < state->dish_count; ++i) {
        if (state->dishes[i].id != i + 1 ||
            state->dishes[i].store_id < 1 ||
            state->dishes[i].store_id > state->store_count ||
            state->dishes[i].available < 0 ||
            state->dishes[i].reserved < 0 ||
            !has_terminator(state->dishes[i].name, NAME_LEN) ||
            !has_terminator(state->dishes[i].category, NAME_LEN)) return 0;
    }
    for (i = 0; i < state->order_count; ++i) {
        if (state->orders[i].id != i + 1 ||
            state->orders[i].customer_id < 1 ||
            state->orders[i].customer_id > state->user_count ||
            state->orders[i].store_id < 1 ||
            state->orders[i].store_id > state->store_count ||
            state->orders[i].courier_id < 0 ||
            state->orders[i].courier_id > state->user_count ||
            state->orders[i].refund_id < 0 ||
            state->orders[i].refund_id > state->refund_count ||
            state->orders[i].status < ORDER_PENDING ||
            state->orders[i].status > ORDER_CLOSED ||
            !has_terminator(state->orders[i].request_id, NAME_LEN) ||
            !has_terminator(state->orders[i].address, TEXT_LEN) ||
            !has_terminator(state->orders[i].region, NAME_LEN) ||
            !has_terminator(state->orders[i].phone, PHONE_LEN) ||
            !has_terminator(state->orders[i].note, TEXT_LEN)) return 0;
    }
    for (i = 0; i < state->item_count; ++i) {
        if (state->items[i].order_id < 1 ||
            state->items[i].order_id > state->order_count ||
            state->items[i].dish_id < 1 ||
            state->items[i].dish_id > state->dish_count ||
            state->items[i].quantity < 1 ||
            state->items[i].quantity > 99 ||
            state->items[i].hold_state < 1 ||
            state->items[i].hold_state > 3 ||
            !has_terminator(state->items[i].dish_name, NAME_LEN)) return 0;
        if (state->items[i].hold_state == 1)
            held[state->items[i].dish_id - 1] += state->items[i].quantity;
    }
    for (i = 0; i < state->dish_count; ++i) {
        if (held[i] != state->dishes[i].reserved) return 0;
    }
    for (i = 0; i < state->refund_count; ++i) {
        if (state->refunds[i].id != i + 1 ||
            state->refunds[i].order_id < 1 ||
            state->refunds[i].order_id > state->order_count ||
            !has_terminator(state->refunds[i].reason, TEXT_LEN) ||
            !has_terminator(state->refunds[i].response, TEXT_LEN)) return 0;
    }
    for (i = 0; i < state->review_count; ++i) {
        if (state->reviews[i].id != i + 1 ||
            state->reviews[i].order_id < 1 ||
            state->reviews[i].order_id > state->order_count ||
            !has_terminator(state->reviews[i].content, TEXT_LEN) ||
            !has_terminator(state->reviews[i].reply, TEXT_LEN)) return 0;
    }
    for (i = 0; i < state->complaint_count; ++i) {
        if (state->complaints[i].id != i + 1 ||
            state->complaints[i].order_id < 1 ||
            state->complaints[i].order_id > state->order_count ||
            !has_terminator(state->complaints[i].content, TEXT_LEN) ||
            !has_terminator(state->complaints[i].response, TEXT_LEN)) return 0;
    }
    for (i = 0; i < state->audit_count; ++i) {
        if (!has_terminator(state->audits[i].action, NAME_LEN) ||
            !has_terminator(state->audits[i].detail, TEXT_LEN)) return 0;
    }
    return 1;
}

int app_load(App *app)
{
    FILE *file;
    AppState *copy;
    size_t bytes;
    file = fopen(app->data_path, "rb");
    if (file == NULL) {
        if (errno == ENOENT) {
            app_set_error(app, "数据文件不存在，将建立演示数据。");
            return 0;
        }
        app_set_error(app, "无法读取数据文件，请检查文件权限。");
        return -1;
    }
    copy = (AppState *)malloc(sizeof(*copy));
    if (copy == NULL) {
        fclose(file);
        app_set_error(app, "内存不足，无法读取数据。");
        return -1;
    }
    bytes = fread(copy, 1, sizeof(*copy), file);
    if (bytes != sizeof(*copy) || fgetc(file) != EOF ||
        !app_valid_state(copy)) {
        free(copy);
        fclose(file);
        app_set_error(app, "数据文件版本不符或已损坏，请备份后处理。");
        return -1;
    }
    fclose(file);
    memcpy(&app->data, copy, sizeof(*copy));
    free(copy);
    app->error[0] = '\0';
    return 1;
}

int app_save(App *app)
{
    FILE *file;
    char temporary[sizeof(app->data_path) + 8];
    if (!app_valid_state(&app->data)) {
        app_set_error(app, "内存中的数据校验失败，未保存。");
        return 0;
    }
    snprintf(temporary, sizeof(temporary), "%s.tmp", app->data_path);
    file = fopen(temporary, "wb");
    if (file == NULL) {
        app_set_error(app, "无法创建临时数据文件。");
        return 0;
    }
    if (fwrite(&app->data, 1, sizeof(app->data), file) != sizeof(app->data)) {
        fclose(file);
        remove(temporary);
        app_set_error(app, "写入数据失败。");
        return 0;
    }
    if (fflush(file) != 0) {
        fclose(file);
        remove(temporary);
        app_set_error(app, "刷新数据文件失败。");
        return 0;
    }
    if (fclose(file) != 0) {
        remove(temporary);
        app_set_error(app, "关闭数据文件失败。");
        return 0;
    }
    if (!MoveFileExA(temporary, app->data_path,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(temporary);
        app_set_error(app, "无法替换原数据文件。");
        return 0;
    }
    app->error[0] = '\0';
    return 1;
}

User *app_user(App *app, int id)
{
    if (id < 1 || id > app->data.user_count) return NULL;
    return &app->data.users[id - 1];
}

Store *app_store(App *app, int id)
{
    if (id < 1 || id > app->data.store_count) return NULL;
    return &app->data.stores[id - 1];
}

Dish *app_dish(App *app, int id)
{
    if (id < 1 || id > app->data.dish_count) return NULL;
    return &app->data.dishes[id - 1];
}

Order *app_order(App *app, int id)
{
    if (id < 1 || id > app->data.order_count) return NULL;
    return &app->data.orders[id - 1];
}

Refund *app_refund(App *app, int id)
{
    if (id < 1 || id > app->data.refund_count) return NULL;
    return &app->data.refunds[id - 1];
}

Review *app_review_for_order(App *app, int order_id)
{
    int i;
    for (i = 0; i < app->data.review_count; ++i) {
        if (app->data.reviews[i].order_id == order_id)
            return &app->data.reviews[i];
    }
    return NULL;
}

Complaint *app_complaint(App *app, int id)
{
    if (id < 1 || id > app->data.complaint_count) return NULL;
    return &app->data.complaints[id - 1];
}

const char *role_name(Role role)
{
    switch (role) {
    case ROLE_CUSTOMER: return "顾客";
    case ROLE_MERCHANT: return "商家";
    case ROLE_COURIER: return "配送员";
    case ROLE_ADMIN: return "管理员";
    default: return "未知";
    }
}

const char *order_status_name(OrderStatus status)
{
    switch (status) {
    case ORDER_PENDING: return "待付款";
    case ORDER_PAID: return "已付款待接单";
    case ORDER_COOKING: return "制作中";
    case ORDER_READY: return "待取餐";
    case ORDER_DELIVERING: return "配送中";
    case ORDER_COMPLETED: return "已完成";
    case ORDER_CANCELLED: return "已取消";
    case ORDER_CLOSED: return "已关闭";
    default: return "未知";
    }
}

const char *refund_status_name(RefundStatus status)
{
    switch (status) {
    case REFUND_NONE: return "无";
    case REFUND_APPLIED: return "待审核";
    case REFUND_APPROVED: return "已批准";
    case REFUND_REJECTED: return "已拒绝";
    case REFUND_DONE: return "已完成";
    default: return "未知";
    }
}

void format_money(int fen, char *buffer, size_t size)
{
    unsigned int value = fen < 0 ? 0u - (unsigned int)fen :
                                  (unsigned int)fen;
    snprintf(buffer, size, "%s%u.%02u 元", fen < 0 ? "-" : "",
             value / 100, value % 100);
}

void format_time(time_t value, char *buffer, size_t size)
{
    struct tm local;
    if (value == 0) {
        app_copy(buffer, size, "--");
        return;
    }
    if (localtime_s(&local, &value) != 0) {
        app_copy(buffer, size, "--");
        return;
    }
    strftime(buffer, size, "%Y-%m-%d %H:%M", &local);
}

void app_audit(App *app, int actor, int order_id,
               const char *action, const char *detail)
{
    Audit *entry;
    if (app->data.audit_count == MAX_AUDITS) {
        memmove(&app->data.audits[0], &app->data.audits[1],
                sizeof(Audit) * (MAX_AUDITS - 1));
        app->data.audit_count--;
    }
    entry = &app->data.audits[app->data.audit_count++];
    memset(entry, 0, sizeof(*entry));
    entry->actor_id = actor;
    entry->order_id = order_id;
    entry->at = time(NULL);
    app_copy(entry->action, sizeof(entry->action), action);
    app_copy(entry->detail, sizeof(entry->detail), detail);
}
