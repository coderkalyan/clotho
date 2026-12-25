// 18.6.2, 18.8: the hooks are called only on random object members that are
// enabled, so not on an object whose handle is inactive nor on those inside it.
class Leaf;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Child;
  rand Leaf leaf = new;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand Child c = new;
endclass

module top;
  Parent p = new;
  int ok;

  task show(string tag);
    $display("%s: ok=%0d child %0d %0d leaf %0d %0d", tag, ok, p.c.pre,
             p.c.post, p.c.leaf.pre, p.c.leaf.post);
  endtask

  initial begin
    p.c.rand_mode(0);
    ok = p.randomize();
    show("off");
    p.c.rand_mode(1);
    ok = p.randomize();
    show("on");
  end
endmodule
