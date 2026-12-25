// 8.11: this is a handle to the object the method was called on. It can be
// returned, passed and compared, and is unchanged by a call on another object.
class Node;
  int v;
  Node friend_node;
  function new(int v);
    this.v = v;
  endfunction
  function Node add(int n);
    v = v + n;
    return this;
  endfunction
  function void accept(Node other);
    friend_node = other;
    v = v + 100;
  endfunction
  function void meet(Node other);
    other.accept(this);
    v = v + 1;
  endfunction
  function bit is_me(Node other);
    return this == other;
  endfunction
endclass

module top;
  Node a, b;
  initial begin
    a = new(1);
    b = new(20);
    $display("chained %0d", a.add(1).add(2).v);
    a.meet(b);
    $display("after meet %0d %0d", a.v, b.v);
    $display("passed %0d %0d", b.friend_node == a, a.friend_node == null);
    $display("compared %0d %0d", a.is_me(a), a.is_me(b));
  end
endmodule
