// 7.8.5: a type containing a real is an illegal index type.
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
  int b[real_key_t];
  int c[color_t];
  initial $display("ok");
endmodule
