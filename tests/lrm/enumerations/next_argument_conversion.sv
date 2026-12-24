// 6.19.5.3, 10.8, 6.12.1: N is passed as if assigned to an int unsigned: a real is rounded,
// x bits become 0 and a narrow sum keeps its carry.
module top;
  typedef enum {A, B, C, D, E} e_t;
  e_t v;
  real r;
  logic [1:0] x;
  bit [1:0] a, b;
  initial begin
    v = B;
    r = 1.6;
    x = 2'bx1;
    a = 3;
    b = 3;
    $display("real %0d", v.next(r));
    $display("x bit %0d", v.next(x));
    $display("sum %0d", v.next(a + b));
  end
endmodule
