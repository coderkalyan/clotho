// 26.3, 23.9: a name explicitly imported in a header is not also a port of the module.
package p;
  int level = 9;
endpackage

module top import p::level; (input logic [3:0] level);
  initial $display("done");
endmodule
