// 23.10.4.1: a defparam whose target does not exist once elaboration is complete is an error.
module top;
  defparam nosuch.P = 1;
endmodule
