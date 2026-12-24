// 7.8.5: real is an illegal index type.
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
  int a[real];
  int b[key_t];
  int c[color_t];
  initial $display("ok");
endmodule
