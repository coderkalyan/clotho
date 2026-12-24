// 18.6.2, 18.8: a rand_mode changed in pre_randomize() applies to the call in
// progress. An object whose handle is made inactive there is not randomized and
// its hooks do not run.
class Child;
  rand int v = 1;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand int x = 1;
  rand Child c = new;
  function void pre_randomize();
    x.rand_mode(0);
    c.rand_mode(0);
  endfunction
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("variable: ok=%0d x=%0d", ok, p.x);
    $display("object: v=%0d pre=%0d post=%0d", p.c.v, p.c.pre, p.c.post);
  end
endmodule
