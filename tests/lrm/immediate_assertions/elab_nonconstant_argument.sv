// 20.10.1: the arguments of an elaboration severity task are constant expressions; a variable is not one.
module top;
  int v = 3;
  $info("v is %0d", v);
  initial $display("simulated");
endmodule
