#ifndef YICAN_MODEL_H
#define YICAN_MODEL_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define MAX_USERS 64
#define MAX_STORES 16
#define MAX_DISHES 128
#define MAX_ORDERS 256
#define MAX_ITEMS 1024
#define MAX_REFUNDS 256
#define MAX_REVIEWS 256
#define MAX_COMPLAINTS 256
#define MAX_AUDITS 2048
#define MAX_CART 32

#define NAME_LEN 64
#define TEXT_LEN 256
#define PHONE_LEN 32
#define TIMEOUT_PAYMENT 900
#define TIMEOUT_ACCEPT 300
#define TIMEOUT_TAKE 600
#define TIMEOUT_PICKUP 900
#define TIMEOUT_DELIVERY 3600

typedef enum {
    ROLE_CUSTOMER = 1,
    ROLE_MERCHANT = 2,
    ROLE_COURIER = 3,
    ROLE_ADMIN = 4
} Role;

typedef enum {
    ORDER_PENDING = 1,
    ORDER_PAID,
    ORDER_COOKING,
    ORDER_READY,
    ORDER_DELIVERING,
    ORDER_COMPLETED,
    ORDER_CANCELLED,
    ORDER_CLOSED
} OrderStatus;

typedef enum {
    REFUND_NONE = 0,
    REFUND_APPLIED,
    REFUND_APPROVED,
    REFUND_REJECTED,
    REFUND_DONE
} RefundStatus;

typedef struct {
    int id;
    Role role;
    int active;
    int store_id;
    char name[NAME_LEN];
    char phone[PHONE_LEN];
    char salt[33];
    char password_hash[65];
} User;

typedef struct {
    int id;
    int merchant_id;
    int open;
    int delivery_fee_fen;
    char name[NAME_LEN];
    char region[NAME_LEN];
} Store;

typedef struct {
    int id;
    int store_id;
    int on_shelf;
    int price_fen;
    int packaging_fen;
    int available;
    int reserved;
    int version;
    char name[NAME_LEN];
    char category[NAME_LEN];
} Dish;

typedef struct {
    int id;
    int customer_id;
    int store_id;
    int courier_id;
    int total_fen;
    int food_fen;
    int packaging_fen;
    int delivery_fen;
    int refund_id;
    int payment_attempts;
    int payment_unknown;
    int version;
    OrderStatus status;
    time_t created_at;
    time_t paid_at;
    time_t accepted_at;
    time_t ready_at;
    time_t taken_at;
    time_t picked_at;
    time_t completed_at;
    char request_id[NAME_LEN];
    char address[TEXT_LEN];
    char region[NAME_LEN];
    char phone[PHONE_LEN];
    char note[TEXT_LEN];
} Order;

typedef struct {
    int order_id;
    int dish_id;
    int quantity;
    int unit_price_fen;
    int packaging_fen;
    int hold_state; /* 1 reserved, 2 consumed, 3 released */
    char dish_name[NAME_LEN];
} OrderItem;

typedef struct {
    int id;
    int order_id;
    int applicant_id;
    int amount_fen;
    int reviewer_id;
    RefundStatus status;
    time_t created_at;
    time_t reviewed_at;
    char reason[TEXT_LEN];
    char response[TEXT_LEN];
} Refund;

typedef struct {
    int id;
    int order_id;
    int customer_id;
    int rating;
    time_t created_at;
    char content[TEXT_LEN];
    char reply[TEXT_LEN];
} Review;

typedef struct {
    int id;
    int order_id;
    int customer_id;
    int handled;
    int handler_id;
    time_t created_at;
    char content[TEXT_LEN];
    char response[TEXT_LEN];
} Complaint;

typedef struct {
    int actor_id;
    int order_id;
    time_t at;
    char action[NAME_LEN];
    char detail[TEXT_LEN];
} Audit;

typedef struct {
    int dish_id;
    int quantity;
} CartLine;

typedef struct {
    CartLine lines[MAX_CART];
    int count;
    int store_id;
} Cart;

typedef struct {
    uint32_t magic;
    uint32_t version;
    int user_count;
    int store_count;
    int dish_count;
    int order_count;
    int item_count;
    int refund_count;
    int review_count;
    int complaint_count;
    int audit_count;
    User users[MAX_USERS];
    Store stores[MAX_STORES];
    Dish dishes[MAX_DISHES];
    Order orders[MAX_ORDERS];
    OrderItem items[MAX_ITEMS];
    Refund refunds[MAX_REFUNDS];
    Review reviews[MAX_REVIEWS];
    Complaint complaints[MAX_COMPLAINTS];
    Audit audits[MAX_AUDITS];
} AppState;

typedef struct {
    AppState data;
    Cart cart;
    int current_user_id;
    char data_path[512];
    char error[TEXT_LEN];
} App;

void app_init(App *app, const char *data_path);
int app_load(App *app);
int app_save(App *app);
void app_seed(App *app);
void app_set_error(App *app, const char *message);
void app_audit(App *app, int actor, int order_id,
               const char *action, const char *detail);
void app_copy(char *target, size_t capacity, const char *source);
int app_parse_int(const char *text, int minimum, int maximum, int *value);
int app_valid_state(const AppState *state);

User *app_user(App *app, int id);
Store *app_store(App *app, int id);
Dish *app_dish(App *app, int id);
Order *app_order(App *app, int id);
Refund *app_refund(App *app, int id);
Review *app_review_for_order(App *app, int order_id);
Complaint *app_complaint(App *app, int id);
const char *role_name(Role role);
const char *order_status_name(OrderStatus status);
const char *refund_status_name(RefundStatus status);
void format_money(int fen, char *buffer, size_t size);
void format_time(time_t value, char *buffer, size_t size);

int auth_login(App *app, const char *name, const char *password);
void auth_logout(App *app);
int auth_register(App *app, const char *name,
                  const char *phone, const char *password);
int admin_create_user(App *app, Role role, const char *name,
                      const char *phone, const char *password, int store_id);
int admin_set_user_active(App *app, int user_id, int active);

int cart_add(App *app, int dish_id, int quantity);
int cart_change(App *app, int dish_id, int quantity);
void cart_clear(App *app);
int cart_totals(App *app, int *food, int *packaging, int *delivery);
int order_place(App *app, const char *request_id, const char *region,
                const char *address, const char *phone, const char *note);
int order_pay(App *app, int order_id, int result);
int order_cancel(App *app, int order_id, const char *reason);
int merchant_set_store_open(App *app, int store_id, int open);
int merchant_set_dish_stock(App *app, int dish_id, int available,
                            const char *reason);
int merchant_accept(App *app, int order_id);
int merchant_reject(App *app, int order_id, const char *reason);
int merchant_ready(App *app, int order_id);
int courier_take(App *app, int order_id);
int courier_release(App *app, int order_id, const char *reason);
int courier_pickup(App *app, int order_id);
int courier_deliver(App *app, int order_id);
int courier_exception(App *app, int order_id, const char *reason);
int refund_apply(App *app, int order_id, const char *reason);
int refund_decide(App *app, int refund_id, int approve,
                  const char *response);
int review_submit(App *app, int order_id, int rating,
                  const char *content);
int review_reply(App *app, int review_id, const char *reply);
int complaint_submit(App *app, int order_id, const char *content);
int complaint_handle(App *app, int complaint_id, const char *response);
int admin_resolve_exception(App *app, int order_id, int cancel,
                            const char *reason);
int app_tick(App *app, time_t now);

#endif
