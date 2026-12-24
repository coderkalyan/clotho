// 6.5: a force overrides a net; on release the net returns to the resolved value, here one
// that its drivers took on during the force.
module top;
  logic a, b;
  wire w;
  assign w = a;
  assign w = b;
  initial begin
    a = 1'b1;
    b = 1'bz;
    #1 $display("%b", w);
    force w = 1'b0;
    #1 $display("%b", w);
    a = 1'b0;
    b = 1'b1;
    #1 $display("%b", w);
    release w;
    #1 $display("%b", w);
  end
endmodule
