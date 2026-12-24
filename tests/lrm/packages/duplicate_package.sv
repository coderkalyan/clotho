// 3.13: a package name is not used again to declare another package.
package p; int x = 1; endpackage
package p; int y = 2; endpackage

module top;
  initial $display("done");
endmodule
