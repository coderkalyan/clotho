// 26.7: users cannot insert declarations into the built-in package.
package std; int extra = 1; endpackage

module top;
  initial $display("done");
endmodule
