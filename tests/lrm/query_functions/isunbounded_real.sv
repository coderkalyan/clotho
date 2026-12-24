// 20.6.3: the argument may be any parameter, also one that cannot hold $.
module top;
  parameter real R = 3.5;
  initial $display("%b", $isunbounded(R));
endmodule
