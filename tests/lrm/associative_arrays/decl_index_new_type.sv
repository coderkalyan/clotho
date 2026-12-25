// 7.8: the index type shall not declare a type.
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
  int c[enum {UP, DOWN}];
  initial $display("ok");
endmodule
