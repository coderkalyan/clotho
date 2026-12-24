// 26.6 example p6: a named export is a reference, so the name is not declared after it.
package p1;
  int x = 1;
endpackage

package p6;
  import p1::*;
  export p1::x;
  int x;
endpackage

module top;
  initial $display("done");
endmodule
