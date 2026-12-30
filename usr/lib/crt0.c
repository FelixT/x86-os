#include "../prog.h"

static int p_handle_count = 0;
static handle_t *p_handles = NULL;
static handle_t p_root = -1;

extern int main(int argc, char **args);

void _start(int argc, char **args, int handle_count, handle_t *handles, handle_t root) {
   p_handle_count = handle_count;
   p_handles = handles;
   p_root = root;

   int r = main(argc, args);
   exit(r);
}

int get_handle_count() {
   return p_handle_count;
}

handle_t *get_handles() {
   return p_handles;
}

handle_t get_root() {
   return p_root;
}
