// 23.7.1: a prefix visible as a class is that class, not the package of the same name.
package c;
  int v = 2;
endpackage

module top;
  class c;
    static int v = 1;
  endclass

  initial begin
    #1;
    $display("%0d", c::v);
  end
endmodule
