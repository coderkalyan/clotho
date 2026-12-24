// 10.6.2: a force overrides the drivers rather than joining them, so a net forced to
// z is z although a driver drives 1.
module top;
  logic a = 1'b1;
  wire w;

  assign w = a;

  initial begin
    #1 force w = 1'bz;
    #1 $display("forced: %b", w);
    release w;
    #1 $display("released: %b", w);
  end
endmodule
