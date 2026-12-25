// 23.3.2.4: .name imports a name from a wildcard-imported package, and a later .* then
// connects to the imported name.
package p;
  logic [7:0] sig = 8'h5A;
endpackage

module top;
  import p::*;
  show u1(.sig);
  show u2(.*);
  initial #1 $display(".name: %h, then .*: %h", u1.sig, u2.sig);
endmodule

module show(input logic [7:0] sig = 8'h00);
endmodule
