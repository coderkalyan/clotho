// 23.10.1: parameters in the value of a defparam shall be declared in the module that holds it.
module leaf;
  parameter int P = 1;
endmodule
module top;
  leaf a();
  leaf b();
  defparam a.P = b.P;
endmodule
