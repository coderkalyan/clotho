// 23.10.4.1: a defparam in a generate block that is not instantiated needs no target.
module top;
  parameter int USE = 0;
  if (USE) begin : g
    defparam nosuch.P = 1;
  end
  initial $display("elaborated");
endmodule
