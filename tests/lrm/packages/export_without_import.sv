// 26.6: a named export needs an import, or a candidate for one, from that package.
package p1;
  int x = 1;
endpackage

package p2;
  export p1::x;
endpackage

module top;
  initial $display("done");
endmodule
