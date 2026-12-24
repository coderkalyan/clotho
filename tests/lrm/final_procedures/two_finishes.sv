// Two processes call $finish at the same time. Whether or not the second call is
// reached, the final procedure triggers once.
module top;
  initial #5 $finish;
  initial #5 $finish;

  final $display("final");
endmodule
