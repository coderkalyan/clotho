// 18.8, 18.5.8: the mode belongs to the handle, not to the object. An object
// behind an inactive handle is still randomized, once, when an active handle
// reaches it too, and always when its own randomize() is called. Each line covers
// 20 calls. A correct simulator fails with probability 2 * 2**-640.
class Child;
  rand int v;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand Child left, right;
endclass

module top;
  Parent p = new;
  Child c = new;

  task phase(string tag, bit direct);
    int ok, old;
    bit changed;
    ok = 0;
    changed = 0;
    c.pre = 0;
    c.post = 0;
    repeat (20) begin
      old = c.v;
      if (direct) ok += c.randomize();
      else ok += p.randomize();
      if (c.v != old) changed = 1;
    end
    $display("%s: ok=%0d changed=%0d pre=%0d post=%0d", tag, ok, changed, c.pre,
             c.post);
  endtask

  initial begin
    p.left = c;
    p.right = c;
    p.left.rand_mode(0);
    phase("left off", 0);
    p.right.rand_mode(0);
    phase("both off", 0);
    phase("called directly", 1);
  end
endmodule
