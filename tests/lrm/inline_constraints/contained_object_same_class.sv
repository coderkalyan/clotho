// The block applies to the object of the call only. A contained object of the same class is
// randomized without it (18.5.8, 18.7).
module t;
  class Node;
    rand bit [15:0] x;
    rand Node next;
  endclass

  class Fixed extends Node;
    constraint own { x == 7; }
  endclass

  Node node;
  Fixed last;
  int ret;

  initial begin
    node = new;
    last = new;
    node.next = last;
    ret = node.randomize() with { x == 5; };
    $display("returned %0d: %0d, next %0d", ret, node.x, last.x);
  end
endmodule
