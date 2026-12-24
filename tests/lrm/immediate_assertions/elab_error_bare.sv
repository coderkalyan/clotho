// 20.10.1: $error needs neither a generate construct around it nor a message to stop the design.
module top;
  parameter int N = 4;
  $error;
  initial $display("simulated");
endmodule
