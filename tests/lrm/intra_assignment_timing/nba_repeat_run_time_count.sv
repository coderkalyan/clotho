// LRM 9.4.5: a count that is negative, zero or unknown at run time does not wait, and a large one
// is not cut short.
module top;
  event e;
  int a = 0, b = 0, c = 0, g = 0, h = 0, k = 0;
  int i = -2;
  logic [7:0] u = 'x;
  byte unsigned p = 200;
  real r = -1.5;
  longint n = 64'h1_0000_0000;
  int o = 0;

  initial begin
    a <= repeat (i) @(e) 1;
    b <= repeat (u) @(e) 1;
    c <= repeat (r) @(e) 1;
    g <= repeat (p) @(e) 1;
    h <= repeat (n) @(e) 1;
    k <= repeat (n + 1) @(e) 1;
    // Not waiting, it is an update of this moment, in the order of the statements.
    o <= 1;
    o <= repeat (i) @(e) 2;
    o <= #(i - i) 3;
    o[2] <= 1;
    #0 $display("before %0d%0d%0d", a, b, c);
    #1 $display("after %0d%0d%0d order %0d", a, b, c, o);
    repeat (199) begin
      -> e;
      #1;
    end
    $display("199: %0d %0d %0d", g, h, k);
    -> e;
    #1 $display("200: %0d %0d %0d", g, h, k);
  end
endmodule
