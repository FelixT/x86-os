#include "prog.h"
#include "lib/stdio.h"

int d = 10;

void timer_callback(handle_t conn_h, uint32_t flags) {
    (void)conn_h;
    (void)flags;
    printf("Subroutine hit %i\n", d);
    redraw();
    d += 10;
    end_subroutine();
}

int main(int argc, char **args) {
   (void)argc;
   (void)args;
    set_window_title("Prog3");

    handle_t port_h;
    int r = create_port(NULL, false, &port_h);
    if(r < 0) {
        printf("couldn't create port: %i\n", r);
        return 1;
    }
    handle_t timer_h = timer_create(port_h, 100, true);
    if(timer_h < 0) {
        printf("couldn't create timer\n");
        return 1;
    }

    write_str("Test123\n");
    override_msg(&timer_callback);

    // main program loop
    while(true)
        snooze();
   return 0;
}
