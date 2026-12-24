// 11.3, 11.4.11, Syntax 11-2: an attribute can follow an operator, for ?: after the
// question mark, and does not change the value.
module t;
  logic one = 1'b1;
  logic [3:0] a = 4'b0110, b = 4'b0011;
  initial begin
    $display("?: %b", one ? (* no_glitch *) a : b);
    $display("&: %b", a & (* mode = "fast" *) b);
    $display("~: %b", ~ (* keep = 1 *) a);
  end
endmodule
