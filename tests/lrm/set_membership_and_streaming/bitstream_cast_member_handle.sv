// 6.24.3, 11.4.14.1: a null member handle gives no bits, so a cast of an object that has a
// member handle is checked against the size it has when it runs.
module top;
  class Leaf;
    byte b = 2;
  endclass

  class Node;
    byte a = 1;
    Leaf h;
  endclass

  Node n = new;

  initial begin
    $display("%h %0d", byte'(n), $bits(n));
    n.h = new;
    $display("%h %0d", shortint'(n), $bits(n));
  end
endmodule
