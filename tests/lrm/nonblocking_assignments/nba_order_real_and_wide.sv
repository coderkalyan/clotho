// 4.6 b), 10.4.2, 9.4.5, 9.4.2: updates of a real, a wide vector and a variable have
// one order.
module top;
  real r = 0.0;
  logic [99:0] w = '0;
  logic a = 0;
  int p = 0, q = 0, s = 0, t = 0;

  initial begin
    p <= @(r) 1;
    p <= @(posedge a) 2;
    q <= @(posedge a) 1;
    q <= @(posedge w[80]) 2;
    #1 r <= 1.5;
    a <= 1;
    w[80] <= 1;
    #1 $display("real, variable, wide %0d %0d", p, q);

    r = 0.0;
    w = '0;
    a = 0;
    s <= @(posedge w[80]) 1;
    s <= @(posedge a) 2;
    t <= @(posedge a) 1;
    t <= @(r) 2;
    #1 w[80] <= 1;
    a <= 1;
    r <= 1.5;
    #1 $display("wide, variable, real %0d %0d", s, t);
  end
endmodule
