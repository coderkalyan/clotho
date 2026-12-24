// 23.7 example: s1 is an enclosing scope; s2 is an instance not yet visible, so the import supplies it.
package p;
  struct { int x; } s1;
  struct { int x; } s2;
endpackage

module leaf;
  int x;
endmodule

module top;
  import p::*;
  if (1) begin : s1
    initial begin
      s1.x = 1;
      s2.x = 2;
    end
    int x;
    leaf s2();
  end
  initial begin
    #1;
    $display("scope s1 %0d, package s1 %0d", top.s1.x, p::s1.x);
    $display("instance s2 %0d, package s2 %0d", top.s1.s2.x, p::s2.x);
  end
endmodule
