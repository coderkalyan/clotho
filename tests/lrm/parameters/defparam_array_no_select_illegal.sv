// 23.6: a path through an array of instances needs an instance select.
module leaf;
  parameter int P = 0;
endmodule
module top;
  leaf d[1:0]();
  defparam d.P = 7;
endmodule
