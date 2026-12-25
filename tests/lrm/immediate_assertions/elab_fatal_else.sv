// 20.10.1: $fatal in the selected else branch executes, and simulation is not started.
module top;
  parameter int N = 4;
  if (N != 4) begin : taken
  end
  else
    $fatal(1, "N is %0d", N);
  initial $display("simulated");
endmodule
