// type(this) is the enclosing class, with its own parameters and members.
module top;
  class Node #(type T = int);
    T v;
    function type(this) me();
      return this;
    endfunction
  endclass
  class Leaf extends Node #(byte);
    int extra;
    function type(this) self();
      return this;
    endfunction
  endclass
  Node #(int) n;
  Leaf l;
  initial begin
    n = new;
    n.v = 70000;
    n = n.me();
    $display("v %0d", n.v);
    l = new;
    l.extra = 9;
    l = l.self();
    $display("extra %0d", l.extra);
  end
endmodule
