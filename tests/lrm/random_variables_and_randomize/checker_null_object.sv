// 18.11.1, 18.6.2: for randomize(null) a rand handle is state, so its object is
// not randomized and its hooks are not called.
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
  rand Child c = new;
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    p.c.v = 3;
    ok = p.randomize(null);
    $display("object: ok=%0d v=%0d", ok, p.c.v);
    $display("hooks of the object: pre=%0d post=%0d", p.c.pre, p.c.post);
  end
endmodule
