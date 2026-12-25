// 6.6.6, 28.15.3: supply0 is 0 and supply1 is 1 without a driver, and their supply strength
// is not overridden by a strong driver.
module top;
  supply0 a, c;
  supply1 b, d;
  assign c = 1'b1;
  assign d = 1'b0;
  initial begin
    #1;
    $display("undriven %b %b", a, b);
    $display("strong %b %b", c, d);
  end
endmodule
