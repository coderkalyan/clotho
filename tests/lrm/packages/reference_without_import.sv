// Table 26-1: a package's name is undefined in a scope without an import, whatever others import.
package p;
  int x = 1;
endpackage

module other;
  import p::*;
  initial $display("x %0d", x);
endmodule

module top;
  other u();
  initial $display("x %0d", x);
endmodule
