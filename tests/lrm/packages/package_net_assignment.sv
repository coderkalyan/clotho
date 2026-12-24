// 26.2: a net declaration in a package has no implicit continuous assignment.
package p;
  wor [1:0] bus = 2'b01;
endpackage

module top;
  initial $display("done");
endmodule
