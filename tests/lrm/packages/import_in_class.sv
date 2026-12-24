// 26.3: an import statement is illegal directly within a class scope.
package p;
  int x = 1;
endpackage

module top;
  class reader;
    import p::x;
    int y = 2;
  endclass
  reader r = new;
  initial $display("y %0d", r.y);
endmodule
