// 23.10.1: a package parameter is not declared in the module that holds the defparam.
package p;
  parameter int K = 3;
endpackage
module leaf;
  parameter int P = 1;
endmodule
module top;
  leaf u();
  defparam u.P = p::K;
endmodule
