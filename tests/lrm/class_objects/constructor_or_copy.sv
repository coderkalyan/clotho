// 8.7, 8.12, 8.30.2: new(a) calls the constructor with a handle as its argument;
// new a makes a shallow copy. Both are legal for this class.
class Node;
  int x = 1;
  Node prev;
  function new(Node prev);
    this.prev = prev;
  endfunction
endclass

module top;
  Node a, b;
  initial begin
    a = new(null);
    a.x = 5;
    b = new(a);
    $display("constructor: x %0d, prev is a %0d", b.x, b.prev == a);
    b = new a;
    $display("copy: x %0d, prev is a %0d", b.x, b.prev == a);
  end
endmodule
