// 20.10.1: $error executes in the one iteration of a generate loop that selects it.
module top;
  parameter int N = 4;
  for (genvar i = 0; i < N; i++) begin : loop
    if (i == 2) $error("i is %0d", i);
  end
  initial $display("simulated");
endmodule
