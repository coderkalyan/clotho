// 26.6: a named export uses the package name that the import used, not the original package's.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  export p1::x;
endpackage

package p3;
  import p2::x;
  export p1::x;
endpackage

module top;
  initial $display("done");
endmodule
