// 26.3: inside q, the prefix q:: does not add the ability to refer to a later variable.
package q;
  int y = q::x;
  int x = 2;
endpackage

module top;
  initial $display("done");
endmodule
