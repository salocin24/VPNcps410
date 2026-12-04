#include <gtk/gtk.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "vpn.h"

typedef struct {
    GtkWidget *window;

    GtkWidget *interface_entry;
    GtkWidget *listen_port_entry;
    GtkWidget *debug_check;

    GtkWidget *peer_ip_entry;
    GtkWidget *peer_port_entry;
    GtkWidget *peer_summary;
    GtkWidget *peer_count_label;
    GtkWidget *add_peer_button;
    GtkWidget *clear_peer_button;

    GtkWidget *status_label;
    GtkWidget *status_detail_label;
    GtkWidget *connect_button;
    GtkWidget *bytes_sent_label;
    GtkWidget *bytes_received_label;
    GtkWidget *packets_sent_label;
    GtkWidget *packets_received_label;
    GtkWidget *dropped_label;
    gboolean backend_initialized;
    gboolean peer_configured;
    vpn_peer_t peer;
    char peer_ip[VPN_ADDR_LEN];
    uint16_t peer_port;

    guint stats_timer_id;
} AppState;

static void on_message_response(GtkDialog *dialog, int response_id, gpointer user_data)
{
    (void)response_id;
    (void)user_data;
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void show_message(AppState *state, GtkMessageType type, const char *message)
{
    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(state->window),
        GTK_DIALOG_MODAL,
        type,
        GTK_BUTTONS_OK,
        "%s",
        message);

    g_signal_connect(dialog, "response", G_CALLBACK(on_message_response), NULL);
    gtk_window_present(GTK_WINDOW(dialog));
}

static GtkWidget *make_label(const char *text, const char *css_class)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    if (css_class != NULL) {
        gtk_widget_add_css_class(label, css_class);
    }
    return label;
}

static GtkWidget *make_card(void)
{
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_set_hexpand(card, TRUE);
    return card;
}

static GtkWidget *make_metric_card(const char *heading, GtkWidget **value_label)
{
    GtkWidget *card = make_card();
    GtkWidget *heading_label = make_label(heading, "muted");
    *value_label = make_label("0 B", "metric-value");
    gtk_box_append(GTK_BOX(card), heading_label);
    gtk_box_append(GTK_BOX(card), *value_label);
    return card;
}

static GtkWidget *make_entry(const char *initial_value, int width_chars)
{
    GtkWidget *entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(entry), initial_value);
    gtk_entry_set_width_chars(GTK_ENTRY(entry), width_chars);
    gtk_widget_set_hexpand(entry, TRUE);
    return entry;
}

static void set_page_margins(GtkWidget *widget)
{
    gtk_widget_set_margin_top(widget, 24);
    gtk_widget_set_margin_bottom(widget, 24);
    gtk_widget_set_margin_start(widget, 28);
    gtk_widget_set_margin_end(widget, 28);
}

static gboolean parse_port(const char *text, uint16_t *port_out)
{
    char *end = NULL;
    unsigned long value;

    if (text == NULL || *text == '\0') {
        return FALSE;
    }

    value = strtoul(text, &end, 10);
    if (end == text || *end != '\0' || value < 1 || value > 65535) {
        return FALSE;
    }

    *port_out = (uint16_t)value;
    return TRUE;
}

static gboolean valid_ipv4(const char *text)
{
    GInetAddress *address;
    gboolean valid;

    if (text == NULL || *text == '\0') {
        return FALSE;
    }

    address = g_inet_address_new_from_string(text);
    valid = address != NULL &&
            g_inet_address_get_family(address) == G_SOCKET_FAMILY_IPV4;
    if (address != NULL) {
        g_object_unref(address);
    }
    return valid;
}

static char *format_bytes(uint64_t bytes)
{
    if (bytes < 1024) {
        return g_strdup_printf("%llu B", (unsigned long long)bytes);
    }
    if (bytes < 1024ULL * 1024ULL) {
        return g_strdup_printf("%.1f KB", (double)bytes / 1024.0);
    }
    if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        return g_strdup_printf("%.1f MB", (double)bytes / (1024.0 * 1024.0));
    }
    return g_strdup_printf("%.1f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
}

static void update_peer_page(AppState *state)
{
    if (!state->peer_configured) {
        gtk_label_set_text(GTK_LABEL(state->peer_summary),
                           "No peer configured. Add one before connecting.");
        gtk_label_set_text(GTK_LABEL(state->peer_count_label), "0 peers");
    } else {
        int count = state->backend_initialized ? vpn_get_peer_count() : 0;
        const char *state_text = count > 0 ? "Added to backend" : "Ready for backend";
        char *summary = g_strdup_printf("Peer 1\nEndpoint: %s:%u\nStatus: %s",
                                        state->peer_ip,
                                        (unsigned int)state->peer_port,
                                        state_text);
        char *count_text = g_strdup_printf("%d peer", count > 0 ? count : 1);
        gtk_label_set_text(GTK_LABEL(state->peer_summary), summary);
        gtk_label_set_text(GTK_LABEL(state->peer_count_label), count_text);
        g_free(summary);
        g_free(count_text);
    }

    gtk_widget_set_sensitive(state->add_peer_button,
                             !state->peer_configured && !vpn_is_running());
    gtk_widget_set_sensitive(state->clear_peer_button,
                             state->peer_configured && !vpn_is_running());
}

static void update_connection_ui(AppState *state)
{
    gboolean running = vpn_is_running() != 0;

    if (running) {
        gtk_label_set_text(GTK_LABEL(state->status_label), "Connected");
        gtk_label_set_text(GTK_LABEL(state->status_detail_label),
                           "The VPN backend reports that the tunnel is running.");
        gtk_button_set_label(GTK_BUTTON(state->connect_button), "Disconnect");
        gtk_widget_add_css_class(state->status_label, "connected");
    } else {
        gtk_label_set_text(GTK_LABEL(state->status_label), "Disconnected");
        gtk_label_set_text(GTK_LABEL(state->status_detail_label),
                           state->backend_initialized
                               ? "The tunnel is stopped. Your peer configuration is retained."
                               : "Your VPN tunnel is inactive.");
        gtk_button_set_label(GTK_BUTTON(state->connect_button), "Connect");
        gtk_widget_remove_css_class(state->status_label, "connected");
    }

    gtk_widget_set_sensitive(state->interface_entry, !state->backend_initialized);
    gtk_widget_set_sensitive(state->listen_port_entry, !state->backend_initialized);
    gtk_widget_set_sensitive(state->debug_check, !state->backend_initialized);
    gtk_widget_set_sensitive(state->peer_ip_entry,
                             !state->peer_configured && !running);
    gtk_widget_set_sensitive(state->peer_port_entry,
                             !state->peer_configured && !running);
    update_peer_page(state);
}

static gboolean refresh_stats(gpointer user_data)
{
    AppState *state = user_data;
    vpn_stats_t stats = {0};

    if (state->backend_initialized && vpn_get_stats(&stats) == VPN_OK) {
        char *sent = format_bytes(stats.tx_bytes);
        char *received = format_bytes(stats.rx_bytes);
        char *tx_packets = g_strdup_printf("%llu",
                                            (unsigned long long)stats.tx_packets);
        char *rx_packets = g_strdup_printf("%llu",
                                            (unsigned long long)stats.rx_packets);
        char *dropped = g_strdup_printf("%llu",
                                        (unsigned long long)stats.dropped);

        gtk_label_set_text(GTK_LABEL(state->bytes_sent_label), sent);
        gtk_label_set_text(GTK_LABEL(state->bytes_received_label), received);
        gtk_label_set_text(GTK_LABEL(state->packets_sent_label), tx_packets);
        gtk_label_set_text(GTK_LABEL(state->packets_received_label), rx_packets);
        gtk_label_set_text(GTK_LABEL(state->dropped_label), dropped);

        g_free(sent);
        g_free(received);
        g_free(tx_packets);
        g_free(rx_packets);
        g_free(dropped);
    } else {
        gtk_label_set_text(GTK_LABEL(state->bytes_sent_label), "0 B");
        gtk_label_set_text(GTK_LABEL(state->bytes_received_label), "0 B");
        gtk_label_set_text(GTK_LABEL(state->packets_sent_label), "0");
        gtk_label_set_text(GTK_LABEL(state->packets_received_label), "0");
        gtk_label_set_text(GTK_LABEL(state->dropped_label), "0");
    }

    update_connection_ui(state);
    return G_SOURCE_CONTINUE;
}

static gboolean read_local_config(AppState *state,
                                  vpn_config_t *config,
                                  char **error_message)
{
    const char *ifname = gtk_editable_get_text(GTK_EDITABLE(state->interface_entry));
    const char *port_text = gtk_editable_get_text(GTK_EDITABLE(state->listen_port_entry));
    uint16_t port;

    if (ifname == NULL || *ifname == '\0' ||
        strlen(ifname) >= VPN_IFNAME_LEN ||
        strspn(ifname, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != strlen(ifname)) {
        *error_message = g_strdup("Enter a valid interface name (1 to 15 letters, numbers, _, . or -).");
        return FALSE;
    }

    if (!parse_port(port_text, &port)) {
        *error_message = g_strdup("Enter a listening port between 1 and 65535.");
        return FALSE;
    }

    memset(config, 0, sizeof(*config));
    g_strlcpy(config->ifname, ifname, sizeof(config->ifname));
    config->listen_port = port;
    config->debug = gtk_check_button_get_active(GTK_CHECK_BUTTON(state->debug_check));
    return TRUE;
}

static void on_add_peer_clicked(GtkButton *button, gpointer user_data)
{
    AppState *state = user_data;
    const char *ip = gtk_editable_get_text(GTK_EDITABLE(state->peer_ip_entry));
    const char *port_text = gtk_editable_get_text(GTK_EDITABLE(state->peer_port_entry));
    uint16_t peer_port;
    vpn_config_t config;
    vpn_peer_t peer;
    char *error_message = NULL;
    int result;

    (void)button;

    if (state->peer_configured) {
        show_message(state, GTK_MESSAGE_INFO,
                     "This backend currently supports one peer in this GUI. Clear the peer while disconnected before entering another one.");
        return;
    }

    if (!read_local_config(state, &config, &error_message)) {
        show_message(state, GTK_MESSAGE_ERROR, error_message);
        g_free(error_message);
        return;
    }

    if (!valid_ipv4(ip)) {
        show_message(state, GTK_MESSAGE_ERROR,
                     "Enter a valid IPv4 endpoint address for the peer.");
        return;
    }

    if (!parse_port(port_text, &peer_port)) {
        show_message(state, GTK_MESSAGE_ERROR,
                     "Enter a peer port between 1 and 65535.");
        return;
    }

    /* Initialize the real backend and add the peer using the same fields
       populated by test_cli.c. Key generation is not implemented yet, so
       the public key remains zero-filled as it does in the existing CLI test. */
    result = vpn_init(&config);
    if (result != VPN_OK) {
        show_message(state, GTK_MESSAGE_ERROR, vpn_strerror(result));
        return;
    }
    state->backend_initialized = TRUE;

    memset(&peer, 0, sizeof(peer));
    g_strlcpy(peer.endpoint_ip, ip, sizeof(peer.endpoint_ip));
    peer.endpoint_port = peer_port;

    result = vpn_add_peer(&peer);
    if (result != VPN_OK) {
        vpn_cleanup();
        state->backend_initialized = FALSE;
        show_message(state, GTK_MESSAGE_ERROR, vpn_strerror(result));
        update_connection_ui(state);
        return;
    }

    state->peer = peer;
    state->peer_configured = TRUE;
    g_strlcpy(state->peer_ip, ip, sizeof(state->peer_ip));
    state->peer_port = peer_port;

    update_connection_ui(state);
    refresh_stats(state);
}

static void on_clear_peer_clicked(GtkButton *button, gpointer user_data)
{
    AppState *state = user_data;
    (void)button;

    if (vpn_is_running()) {
        show_message(state, GTK_MESSAGE_WARNING,
                     "Disconnect the VPN before clearing its peer configuration.");
        return;
    }

    if (state->backend_initialized) {
        vpn_cleanup();
        state->backend_initialized = FALSE;
    }

    memset(&state->peer, 0, sizeof(state->peer));
    memset(state->peer_ip, 0, sizeof(state->peer_ip));
    state->peer_port = 0;
    state->peer_configured = FALSE;
    update_connection_ui(state);
    refresh_stats(state);
}

static void on_connect_clicked(GtkButton *button, gpointer user_data)
{
    AppState *state = user_data;
    int result;
    (void)button;

    if (vpn_is_running()) {
        result = vpn_stop();
        if (result != VPN_OK) {
            show_message(state, GTK_MESSAGE_ERROR, vpn_strerror(result));
            return;
        }
        update_connection_ui(state);
        refresh_stats(state);
        return;
    }

    if (!state->backend_initialized || !state->peer_configured) {
        show_message(state, GTK_MESSAGE_WARNING,
                     "Configure one peer on the Peers page before connecting.");
        return;
    }

    result = vpn_start();
    if (result != VPN_OK) {
        char *message = g_strdup_printf("Could not start the VPN: %s\n\nCheck Linux TUN device availability, permissions, and whether the UDP port is already in use.",
                                        vpn_strerror(result));
        show_message(state, GTK_MESSAGE_ERROR, message);
        g_free(message);
        update_connection_ui(state);
        return;
    }

    update_connection_ui(state);
    refresh_stats(state);
}

static GtkWidget *build_dashboard(AppState *state)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    GtkWidget *heading = make_label("Dashboard", "page-title");
    GtkWidget *subtitle = make_label("Manage your VPN connection.", "muted");
    GtkWidget *status_card = make_card();
    GtkWidget *status_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *status_text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *status_title = make_label("Connection status", "section-title");
    GtkWidget *connect_button = gtk_button_new_with_label("Connect");
    GtkWidget *config_card = make_card();
    GtkWidget *config_title = make_label("Tunnel configuration", "section-title");
    GtkWidget *config_grid = gtk_grid_new();
    GtkWidget *stats_title = make_label("Traffic statistics", "section-title");
    GtkWidget *stats_grid = gtk_grid_new();
    GtkWidget *warning = make_label(
        "Important: encryption is not implemented yet. Traffic sent through this backend is plaintext.",
        "warning");
    GtkWidget *footer = make_label("VPNcps410 • Linux desktop client", "muted");
    GtkWidget *interface_label = make_label("Interface name", "field-label");
    GtkWidget *port_label = make_label("Listen port", "field-label");
    GtkWidget *debug_label = make_label("Enable debug logging", "field-label");

    set_page_margins(page);
    gtk_box_append(GTK_BOX(page), heading);
    gtk_box_append(GTK_BOX(page), subtitle);

    gtk_widget_add_css_class(status_card, "status-card");
    gtk_box_append(GTK_BOX(status_text_box), status_title);
    state->status_label = make_label("Disconnected", "status-value");
    state->status_detail_label = make_label("Your VPN tunnel is inactive.", "muted");
    gtk_box_append(GTK_BOX(status_text_box), state->status_label);
    gtk_box_append(GTK_BOX(status_text_box), state->status_detail_label);
    gtk_widget_set_hexpand(status_text_box, TRUE);
    gtk_box_append(GTK_BOX(status_row), status_text_box);
    gtk_widget_add_css_class(connect_button, "connect-button");
    state->connect_button = connect_button;
    gtk_box_append(GTK_BOX(status_row), connect_button);
    gtk_box_append(GTK_BOX(status_card), status_row);
    gtk_box_append(GTK_BOX(page), status_card);

    gtk_box_append(GTK_BOX(config_card), config_title);
    gtk_grid_set_row_spacing(GTK_GRID(config_grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(config_grid), 12);
    state->interface_entry = make_entry("ez0", 18);
    state->listen_port_entry = make_entry("51820", 10);
    state->debug_check = gtk_check_button_new();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(state->debug_check), FALSE);
    gtk_grid_attach(GTK_GRID(config_grid), interface_label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(config_grid), port_label, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(config_grid), state->interface_entry, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(config_grid), state->listen_port_entry, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(config_grid), debug_label, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(config_grid), state->debug_check, 1, 2, 1, 1);
    gtk_box_append(GTK_BOX(config_card), config_grid);
    gtk_box_append(GTK_BOX(page), config_card);

    gtk_box_append(GTK_BOX(page), stats_title);
    gtk_grid_set_row_spacing(GTK_GRID(stats_grid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(stats_grid), 10);
    state->bytes_sent_label = NULL;
    state->bytes_received_label = NULL;
    state->packets_sent_label = NULL;
    state->packets_received_label = NULL;
    state->dropped_label = NULL;
    gtk_grid_attach(GTK_GRID(stats_grid), make_metric_card("Data sent", &state->bytes_sent_label), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(stats_grid), make_metric_card("Data received", &state->bytes_received_label), 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(stats_grid), make_metric_card("Packets sent", &state->packets_sent_label), 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(stats_grid), make_metric_card("Packets received", &state->packets_received_label), 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(stats_grid), make_metric_card("Dropped packets", &state->dropped_label), 0, 2, 2, 1);
    gtk_box_append(GTK_BOX(page), stats_grid);
    gtk_box_append(GTK_BOX(page), warning);
    gtk_box_append(GTK_BOX(page), footer);

    g_signal_connect(connect_button, "clicked", G_CALLBACK(on_connect_clicked), state);
    return page;
}

static GtkWidget *build_peers_page(AppState *state)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    GtkWidget *heading = make_label("Peers", "page-title");
    GtkWidget *subtitle = make_label("Configure the remote endpoint for this VPN tunnel.", "muted");
    GtkWidget *form_card = make_card();
    GtkWidget *form_title = make_label("Peer configuration", "section-title");
    GtkWidget *grid = gtk_grid_new();
    GtkWidget *ip_label = make_label("Endpoint IPv4 address", "field-label");
    GtkWidget *port_label = make_label("Endpoint port", "field-label");
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *add_button = gtk_button_new_with_label("Add peer");
    GtkWidget *clear_button = gtk_button_new_with_label("Clear peer");
    GtkWidget *peer_card = make_card();
    GtkWidget *peer_heading_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *peer_title = make_label("Configured peer", "section-title");
    GtkWidget *note = make_label(
        "The current backend has no implemented key-generation function. Following test_cli.c, this GUI uses a zero-filled public key and therefore supports one peer only. Peer removal and peer-status lookup are not implemented in the supplied backend.",
        "warning");

    set_page_margins(page);
    gtk_box_append(GTK_BOX(page), heading);
    gtk_box_append(GTK_BOX(page), subtitle);

    gtk_box_append(GTK_BOX(form_card), form_title);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    state->peer_ip_entry = make_entry("192.168.50.2", 22);
    state->peer_port_entry = make_entry("51820", 10);
    gtk_grid_attach(GTK_GRID(grid), ip_label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), port_label, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->peer_ip_entry, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->peer_port_entry, 1, 1, 1, 1);
    gtk_box_append(GTK_BOX(form_card), grid);

    gtk_widget_add_css_class(add_button, "connect-button");
    gtk_box_append(GTK_BOX(actions), add_button);
    gtk_box_append(GTK_BOX(actions), clear_button);
    gtk_box_append(GTK_BOX(form_card), actions);
    gtk_box_append(GTK_BOX(page), form_card);

    gtk_box_append(GTK_BOX(peer_heading_row), peer_title);
    state->peer_count_label = make_label("0 peers", "muted");
    gtk_widget_set_hexpand(state->peer_count_label, TRUE);
    gtk_label_set_xalign(GTK_LABEL(state->peer_count_label), 1.0f);
    gtk_box_append(GTK_BOX(peer_heading_row), state->peer_count_label);
    gtk_box_append(GTK_BOX(peer_card), peer_heading_row);
    state->peer_summary = make_label("No peer configured. Add one before connecting.", "peer-summary");
    gtk_label_set_wrap(GTK_LABEL(state->peer_summary), TRUE);
    gtk_box_append(GTK_BOX(peer_card), state->peer_summary);
    gtk_box_append(GTK_BOX(page), peer_card);
    gtk_box_append(GTK_BOX(page), note);

    state->add_peer_button = add_button;
    state->clear_peer_button = clear_button;
    g_signal_connect(add_button, "clicked", G_CALLBACK(on_add_peer_clicked), state);
    g_signal_connect(clear_button, "clicked", G_CALLBACK(on_clear_peer_clicked), state);
    return page;
}

static void install_css(void)
{
    static const char *css =
        "window { background: #151a17; color: #edf1eb; }"
        ".sidebar { background: #202b25; padding: 20px 14px; }"
        ".brand { color: #edf1eb; font-size: 18px; font-weight: 700; padding: 8px 6px 22px 6px; }"
        ".card { background: #222d27; border: 1px solid #303c34; border-radius: 10px; padding: 16px; }"
        ".page-title { color: #f1f3ef; font-size: 25px; font-weight: 700; }"
        ".section-title { color: #edf1eb; font-size: 16px; font-weight: 600; }"
        ".muted { color: #aab4ac; }"
        ".field-label { color: #c4cdc5; font-weight: 600; }"
        ".status-value { color: #dce5d7; font-size: 22px; font-weight: 700; }"
        ".status-value.connected { color: #a9c395; }"
        ".metric-value { color: #f0f3ee; font-size: 22px; font-weight: 700; }"
        ".peer-summary { color: #edf1eb; font-size: 14px; }"
        ".warning { color: #d7c48e; background: #29291f; border-radius: 6px; padding: 10px; }"
        ".connect-button { background: #a5b995; color: #172018; font-weight: 700; padding: 8px 18px; }"
        "entry { background: #151c18; color: #edf1eb; border: 1px solid #465248; border-radius: 6px; padding: 7px; }"
        "button { border-radius: 6px; padding: 7px 14px; }"
        "stacksidebar row { border-radius: 6px; margin: 3px 0; padding: 7px; }"
        "stacksidebar row:selected { background: #35443a; color: #edf1eb; }"
        "checkbutton { color: #edf1eb; }";

    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static gboolean on_window_close_request(GtkWindow *window, gpointer user_data)
{
    AppState *state = user_data;
    (void)window;

    if (state->stats_timer_id != 0) {
        g_source_remove(state->stats_timer_id);
        state->stats_timer_id = 0;
    }

    if (vpn_is_running()) {
        vpn_stop();
    }
    if (state->backend_initialized) {
        vpn_cleanup();
        state->backend_initialized = FALSE;
    }
    return FALSE;
}

static void on_activate(GtkApplication *application, gpointer user_data)
{
    AppState *state = user_data;
    GtkWidget *window;
    GtkWidget *root;
    GtkWidget *sidebar_box;
    GtkWidget *brand;
    GtkWidget *sidebar;
    GtkWidget *stack;
    GtkWidget *dashboard;
    GtkWidget *peers;

    if (state->window != NULL) {
        gtk_window_present(GTK_WINDOW(state->window));
        return;
    }

    install_css();

    window = gtk_application_window_new(application);
    state->window = window;
    gtk_window_set_title(GTK_WINDOW(window), "VPNcps410");
    gtk_window_set_default_size(GTK_WINDOW(window), 960, 700);
    gtk_window_set_resizable(GTK_WINDOW(window), TRUE);

    root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    sidebar_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(sidebar_box, "sidebar");
    gtk_widget_set_size_request(sidebar_box, 190, -1);
    brand = make_label("VPNcps410", "brand");
    gtk_box_append(GTK_BOX(sidebar_box), brand);

    stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(stack), 120);
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_set_vexpand(stack, TRUE);

    dashboard = build_dashboard(state);
    peers = build_peers_page(state);
    gtk_stack_add_titled(GTK_STACK(stack), dashboard, "dashboard", "Dashboard");
    gtk_stack_add_titled(GTK_STACK(stack), peers, "peers", "Peers");

    sidebar = gtk_stack_sidebar_new();
    gtk_stack_sidebar_set_stack(GTK_STACK_SIDEBAR(sidebar), GTK_STACK(stack));
    gtk_widget_set_vexpand(sidebar, TRUE);
    gtk_box_append(GTK_BOX(sidebar_box), sidebar);

    gtk_box_append(GTK_BOX(root), sidebar_box);
    gtk_box_append(GTK_BOX(root), stack);
    gtk_window_set_child(GTK_WINDOW(window), root);

    g_signal_connect(window, "close-request", G_CALLBACK(on_window_close_request), state);
    state->stats_timer_id = g_timeout_add_seconds(1, refresh_stats, state);
    refresh_stats(state);
    gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
    GtkApplication *application;
    AppState state = {0};
    int status;

    application = gtk_application_new("edu.cps410.vpncps410", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(application, "activate", G_CALLBACK(on_activate), &state);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
