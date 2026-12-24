// 23.7.1: a name after p:: is looked up in p only, never in the instance hierarchy.
package p;
  int v = 1;
endpackage

module leaf;
  int v = 2;
endmodule

module top;
  leaf u();
  initial begin
    #1;
    $display("%0d", p::u.v);
  end
endmodule
