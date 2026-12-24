// 18.6.2, 18.5.8: the objects to randomize form a set, so the hooks of an object
// run once per call, however many handles reach it.
class Node;
  rand Node peer;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand Node left, right;
endclass

module top;
  Parent p = new;
  Node shared = new;
  Node a = new;
  Node b = new;
  int ok;

  initial begin
    p.left = shared;
    p.right = shared;
    ok = p.randomize();
    $display("two handles: ok=%0d pre=%0d post=%0d", ok, shared.pre, shared.post);
    a.peer = b;
    b.peer = a;
    ok = a.randomize();
    $display("ring: ok=%0d a pre=%0d post=%0d, b pre=%0d post=%0d", ok, a.pre,
             a.post, b.pre, b.post);
  end
endmodule
