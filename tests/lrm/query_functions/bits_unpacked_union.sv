// 20.6.2, 6.24.1: an unpacked union has the size of its largest member, also inside
// a structure.
module top;
  typedef union {byte b; int i; shortint s;} u_t;
  struct {bit f; u_t n;} s;
  initial $display("%0d %0d", $bits(u_t), $bits(s));
endmodule
