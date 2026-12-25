// const'( ) passes the type and value of its operand through unchanged.
module top;
  typedef struct {int a; byte b;} s_t;
  logic signed [7:0] s = -3;
  logic [3:0] v = 4'b1x0z;
  real x = 1.25;
  s_t p, q;
  int r;
  initial begin
    r = const'(s);
    $display("signed %0d", r);
    $display("state %b", const'(v));
    $display("real %0.2f", const'(x));
    p.a = 5;
    p.b = 6;
    q = const'(p);
    $display("struct %0d %0d", q.a, q.b);
  end
endmodule
