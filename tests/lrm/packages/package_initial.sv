// 26.2: a package contains no process outside a checker.
package p;
  int n;
  initial n = 1;
endpackage

module top;
  initial $display("done");
endmodule
