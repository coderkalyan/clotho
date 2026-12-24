// 26.6, A.1.11: an export declaration is a package item, not a module item.
package p;
  int x = 1;
endpackage

module top;
  import p::x;
  export p::x;
  initial $display("done");
endmodule
