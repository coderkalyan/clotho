// 6.12.1: in a conversion to real each x or z bit counts as 0 and the other bits
// keep their value.
module top;
  logic        [7:0] u;
  logic signed [3:0] s;
  integer            n;
  real               r;
  initial begin
    u = 8'b1x0z_0100;
    r = u;
    $display("unsigned %.1f", r);
    s = 4'b1x00;
    r = s;
    $display("sign 1 %.1f", r);
    s = 4'bx111;
    r = s;
    $display("sign x %.1f", r);
    n = 'x;
    r = n;
    $display("all x %.1f", r);
  end
endmodule
