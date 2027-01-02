// 10.6.2: a release that ends a force evaluates the right-hand side again. `$time` is no operand, so only
// the release does here, and not the force. By a ruling, the variable first takes what the
// delayed assignment has delivered, and the new value follows after the delay (10.3.3).
module top;
  logic [7:0] a = 0, v;
  logic [3:0] x, y;
  real base = 0, r;
  assign #5 v = a + $time;
  assign #5 r = base + $time;
  assign #5 {x, y} = a + $time;
  initial begin
    #10 force v = 99;
    force r = 99;
    force x = 4'hf;       // one operand of the concatenation
    #11 release v;        // 21
    release r;
    release x;
    #1  $display("%0d %g %h %h", v, r, x, y);
    #19 $display("%0d %g %h %h", v, r, x, y);
    release v;            // 41: no force holds it, so nothing happens
    release r;
    release x;
    #10 $display("%0d %g %h %h", v, r, x, y);
    $finish;
  end
endmodule
