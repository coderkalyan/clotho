// 23.3.2.4: .* alone does not import a name from a wildcard-imported package, so the
// port takes its default value.
package p;
  logic [7:0] sig = 8'h5A;
endpackage

module top;
  import p::*;
  show u(.*);
  initial #1 $display("sig=%h", u.sig);
endmodule

module show(input logic [7:0] sig = 8'h00);
endmodule
