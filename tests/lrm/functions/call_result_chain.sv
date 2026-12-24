// 13.4.1: methods can be called on the object returned by a call, repeatedly.
class Node;
  Node next;
  int value;

  function new(int v);
    value = v;
  endfunction

  function Node get_next();
    return next;
  endfunction

  function int get_value();
    return value;
  endfunction
endclass

module top;
  function Node first();
    Node n1, n2;
    n1 = new(1);
    n2 = new(2);
    n1.next = n2;
    return n1;
  endfunction

  initial $display("%0d", first().get_next().get_value());
endmodule
