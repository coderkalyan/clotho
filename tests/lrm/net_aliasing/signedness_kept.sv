// Each name keeps its own declaration: s is still signed and u is not.
module top;
  wire signed [3:0] s;
  wire [3:0] u;
  assign u = 4'b1110;
  alias s = u;

  initial begin
    #1 $display("s=%0d u=%0d", s, u);
    $finish;
  end
endmodule
