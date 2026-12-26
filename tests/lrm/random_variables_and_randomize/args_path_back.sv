// 18.11, 18.5.8: the arguments are the complete set of random variables of the
// object randomize() is called on, also when a handle leads back to it: it is taken
// once, its unlisted variable stays and the other object's changes. A correct
// simulator fails with probability below 2**-640.
class Node;
  rand int v;
  rand Node peer;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  Node a = new, b = new;
  int ok;
  bit a_changed, b_changed;

  initial begin
    a.peer = b;
    b.peer = a;
    repeat (20) begin
      a.v = 3;
      b.v = 4;
      ok += a.randomize(peer);
      if (a.v != 3) a_changed = 1;
      if (b.v != 4) b_changed = 1;
    end
    $display("ok=%0d a=%0d b=%0d", ok, a_changed, b_changed);
    $display("hooks: a %0d %0d b %0d %0d", a.pre, a.post, b.pre, b.post);
  end
endmodule
