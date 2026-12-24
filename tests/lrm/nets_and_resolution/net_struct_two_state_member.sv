// 6.7.1 b): every member of an unpacked structure must itself be valid for a net.
module top;
  typedef struct {
    logic a;
    int b;
  } s_t;
  wire s_t n;
endmodule
