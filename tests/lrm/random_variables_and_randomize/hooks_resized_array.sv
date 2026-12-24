// 18.6.2, 18.4: each hook is called on the members the object has at that time.
// An object removed by the resize gets pre_randomize() only, unless another
// active handle still holds it.
class Item;
  rand int v;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class C;
  rand Item q [$];
  rand Item other;
  constraint one { q.size == 1; }
endclass

module top;
  C p = new;
  Item kept = new;
  Item removed = new;
  Item held = new;
  int ok;

  initial begin
    p.q.push_back(kept);
    p.q.push_back(removed);
    p.q.push_back(held);
    p.other = held;
    ok = p.randomize();
    $display("ok=%0d size=%0d", ok, p.q.size());
    $display("kept: pre=%0d post=%0d", kept.pre, kept.post);
    $display("removed: pre=%0d post=%0d", removed.pre, removed.post);
    $display("removed but held: pre=%0d post=%0d", held.pre, held.post);
  end
endmodule
