// 18.4, 18.5.8: the objects to randomize form a set, so rand handles that lead
// back to the first object do not recur, and its variables exist once.
class Node;
  rand bit [3:0] v;
  rand Node peer;
  constraint differ { v != peer.v; }
endclass

module top;
  Node a = new;
  Node b = new;
  int ok;

  initial begin
    a.peer = b;
    b.peer = a;
    ok = a.randomize() with { v == 3; peer.v == 5; };
    $display("ok=%0d a=%0d b=%0d", ok, a.v, b.v);
    ok = a.randomize() with { peer.peer.v != v; };
    $display("a differs from itself: ok=%0d", ok);
  end
endmodule
