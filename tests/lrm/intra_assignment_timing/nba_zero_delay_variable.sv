// A zero delay, literal or found at run time, keeps its place among plain assignments.
module t;
  timeunit 1ns;
  timeprecision 1ns;
  int n = 0;
  logic [3:0] x = 4'bxxxx;
  real f = 0.4;
  int a = 0, b = 0, c = 0, d = 0, l1 = 0, l2 = 0;
  byte p = 0, q = 0;
  logic [3:0] g = 4'h0, h = 4'h0;
  initial begin
    a <= #(n) 1;
    a <= 2;
    b <= #(x) 1;
    b <= 2;
    c <= #(f) 1;
    c <= 2;
    d <= 2;
    d <= #(n) 1;
    l1 <= #0 1;
    l1 <= 2;
    l2 <= 2;
    l2 <= #0 1;
    {p, q} <= #(n) 16'h0102;
    {p, q} <= 16'h0304;
    {g, h} <= #0 8'hab;
    $display("active literal concat=%h %h", g, h);
    #1 $display("zero first=%0d", a);
    $display("x first=%0d", b);
    $display("rounded first=%0d", c);
    $display("zero last=%0d", d);
    $display("literal first=%0d", l1);
    $display("literal last=%0d", l2);
    $display("zero concat first=%0d %0d", p, q);
    $display("literal concat=%h %h", g, h);
  end
endmodule
