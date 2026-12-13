#define main gpiod_agent_main
#include "../src/gpiod.c"
#undef main

struct TestEvent
 { enum gpiod_edge_event_type type;
 };

static struct TestEvent events[8];
static int event_count;
static int wait_error;
static int read_error;
static enum gpiod_line_value input_value;
static gboolean published[16];
static int published_count;
static int request_token;
static struct ABLS_GPIOD_LINE lines[3];
static struct ABLS_GPIOD_VARS vars;
static JsonNode *input;
static int configured_num;
static enum gpiod_line_direction configured_direction;
static enum gpiod_line_edge configured_edge;
static size_t configured_event_buffer_size;

struct gpiod_line_request *__wrap_gpiod_chip_request_lines ( struct gpiod_chip *chip,
                                                             struct gpiod_request_config *req_cfg,
                                                             struct gpiod_line_config *line_cfg )
 { struct gpiod_line_settings *settings = gpiod_line_config_get_line_settings ( line_cfg, configured_num );
   g_assert_nonnull ( settings );
   configured_direction = gpiod_line_settings_get_direction ( settings );
   configured_edge = gpiod_line_settings_get_edge_detection ( settings );
   configured_event_buffer_size = gpiod_request_config_get_event_buffer_size ( req_cfg );
   gpiod_line_settings_free ( settings );
   return (struct gpiod_line_request *)&request_token;
 }

int __wrap_system ( const char *command )
 { return 0; }

int __wrap_gpiod_line_request_set_value ( struct gpiod_line_request *request, unsigned int offset,
                                          enum gpiod_line_value value )
 { return 0; }

int __wrap_gpiod_line_request_wait_edge_events ( struct gpiod_line_request *request, int64_t timeout )
 { g_assert_true ( request == (struct gpiod_line_request *)&request_token );
   g_assert_cmpint ( timeout, ==, 0 );
   if (wait_error) { errno = EIO; return -1; }
   return event_count > 0;
 }

int __wrap_gpiod_line_request_read_edge_events ( struct gpiod_line_request *request,
                                                struct gpiod_edge_event_buffer *buffer, size_t max_events )
 { if (read_error) { errno = EIO; return -1; }
   int count = event_count;
   g_assert_cmpint ( count, <=, max_events );
   event_count = 0;
   return count;
 }

struct gpiod_edge_event *__wrap_gpiod_edge_event_buffer_get_event ( struct gpiod_edge_event_buffer *buffer, unsigned long index )
 { return (struct gpiod_edge_event *)&events[index]; }

enum gpiod_edge_event_type __wrap_gpiod_edge_event_get_event_type ( struct gpiod_edge_event *event )
 { return ((struct TestEvent *)event)->type; }

enum gpiod_line_value __wrap_gpiod_line_request_get_value ( struct gpiod_line_request *request, unsigned int offset )
 { g_assert_cmpuint ( offset, ==, 0 );
   if (input_value == GPIOD_LINE_VALUE_ERROR) errno = EIO;
   return input_value;
 }

void __wrap_Mqtt_Send_DI ( struct ABLS_AGENT *agent, JsonNode *node, gboolean etat )
 { g_assert_true ( node == input );
   g_assert_cmpint ( published_count, <, G_N_ELEMENTS ( published ) );
   published[published_count++] = etat;
   Json_add_bool ( node, "etat", etat );
   Json_add_bool ( node, "need_sync", FALSE );
 }

static void setup ( void )
 { memset ( lines, 0, sizeof(lines) );
   memset ( &vars, 0, sizeof(vars) );
   vars.lignes = lines;
   vars.num_lines = G_N_ELEMENTS ( lines );
   Agent_vars = &vars;
   input = Json_create();
   g_assert_nonnull ( input );
   lines[0].element = input;
   lines[0].gpio_ligne = (struct gpiod_line_request *)&request_token;
   Json_add_bool ( input, "need_sync", TRUE );
   lines[1].gpio_ligne = (struct gpiod_line_request *)&request_token;
   lines[1].mode_inout = TRUE;
   event_count = 0;
   wait_error = 0;
   read_error = 0;
   input_value = GPIOD_LINE_VALUE_INACTIVE;
   published_count = 0;
 }

static void finish ( void )
 { Json_unref ( input );
   Agent_vars = NULL;
 }

static void test_configuration ( void )
 { setup();
   Json_add_int ( input, "num", 0 );
   Json_add_int ( input, "mode_inout", 0 );
   Json_add_int ( input, "mode_activelow", 0 );
   Json_add_string ( input, "description", "input" );
   configured_num = 0;
   Charger_un_gpio ( NULL, 0, input, NULL );
   g_assert_cmpint ( configured_direction, ==, GPIOD_LINE_DIRECTION_INPUT );
   g_assert_cmpint ( configured_edge, ==, GPIOD_LINE_EDGE_BOTH );
   g_assert_cmpuint ( configured_event_buffer_size, ==, GPIOD_EVENT_BATCH_SIZE );
   g_assert_true ( Json_get_bool ( input, "need_sync" ) );

   JsonNode *output = Json_create();
   Json_add_int ( output, "num", 1 );
   Json_add_int ( output, "mode_inout", 1 );
   Json_add_int ( output, "mode_activelow", 1 );
   Json_add_string ( output, "description", "output" );
   configured_num = 1;
   Charger_un_gpio ( NULL, 1, output, NULL );
   g_assert_cmpint ( configured_direction, ==, GPIOD_LINE_DIRECTION_OUTPUT );
   g_assert_cmpint ( configured_edge, ==, GPIOD_LINE_EDGE_NONE );
   g_assert_true ( lines[1].etat );
   Json_unref ( output );
   finish();
 }

static void test_initial_and_edges ( void )
 { setup();
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 1 );
   g_assert_false ( published[0] );
   g_assert_false ( Json_get_bool ( input, "need_sync" ) );

   events[0] = (struct TestEvent){ GPIOD_EDGE_EVENT_RISING_EDGE };
   events[1] = (struct TestEvent){ GPIOD_EDGE_EVENT_FALLING_EDGE };
   event_count = 2;
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 3 );
   g_assert_true ( published[1] );
   g_assert_false ( published[2] );
   finish();
 }

static void test_initial_with_queued_edges ( void )
 { setup();
   input_value = GPIOD_LINE_VALUE_INACTIVE;
   events[0] = (struct TestEvent){ GPIOD_EDGE_EVENT_RISING_EDGE };
   event_count = 1;
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 2 );
   g_assert_false ( published[0] );
   g_assert_true ( published[1] );
   finish();
 }

static void test_errors_retry ( void )
 { setup();
   input_value = GPIOD_LINE_VALUE_ERROR;
   Gpiod_process_inputs ( NULL );
   g_assert_true ( Json_get_bool ( input, "need_sync" ) );
   g_assert_cmpint ( published_count, ==, 0 );
   input_value = GPIOD_LINE_VALUE_ACTIVE;
   wait_error = 1;
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 1 );
   wait_error = 0;
   events[0] = (struct TestEvent){ GPIOD_EDGE_EVENT_FALLING_EDGE };
   event_count = 1;
   read_error = 1;
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 1 );
   read_error = 0;
   Gpiod_process_inputs ( NULL );
   g_assert_cmpint ( published_count, ==, 2 );
   g_assert_true ( published[0] );
   g_assert_false ( published[1] );
   finish();
 }

int main ( int argc, char **argv )
 { g_test_init ( &argc, &argv, NULL );
   g_test_add_func ( "/gpiod/configuration", test_configuration );
   g_test_add_func ( "/gpiod/initial-and-edges", test_initial_and_edges );
   g_test_add_func ( "/gpiod/initial-with-queued-edges", test_initial_with_queued_edges );
   g_test_add_func ( "/gpiod/errors-retry", test_errors_retry );
   return g_test_run();
 }
