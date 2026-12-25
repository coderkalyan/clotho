// 7.8, 7.8.5: legal counterpart of the decl_index_* designs.
module top;
  typedef struct {
    int n;
    string s;
  } key_t;
  typedef struct {
    int n;
    real r;
  } real_key_t;
  typedef enum {RED, GREEN} color_t;
  int a[int];
  int b[key_t];
  int c[color_t];
  initial $display("ok");
endmodule
