// 20.10.1, 23.3.1: a module instantiated only in a block not selected is not in the elaborated model.
module unsupported;
  $error("unsupported configuration");
endmodule
module top;
  parameter int N = 4;
  if (N != 4) begin : g
    unsupported u ();
  end
  initial $display("simulated");
endmodule
