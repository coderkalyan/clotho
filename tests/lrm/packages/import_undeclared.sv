// 26.3: an explicit import names something the package offers, even if the name is never used.
package p;
  int x = 1;
endpackage

module top;
  import p::nosuch;
  initial $display("done");
endmodule
