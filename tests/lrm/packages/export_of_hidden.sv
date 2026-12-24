// 26.6: a named export follows the rules of a direct import, so a local declaration rules it out.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::*;
  int x;
  export p1::x;
endpackage

module top;
  initial $display("done");
endmodule
