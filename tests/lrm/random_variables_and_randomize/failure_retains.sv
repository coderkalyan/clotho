// 18.6.3: when randomize() fails, every random variable keeps its value, x and
// z bits, array sizes and contained objects included, and post_randomize() is
// not called.
class Child;
  rand bit [7:0] v;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  randc bit [3:0] c;
  rand bit [7:0] x;
  rand logic [3:0] l;
  rand bit [7:0] d [];
  rand Child k = new;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    p.c = 5;
    p.x = 17;
    p.l = 4'b1x0z;
    p.d = new [2];
    p.d[0] = 31;
    p.d[1] = 32;
    p.k.v = 6;
    ok = p.randomize() with { d.size == 4; k.v != 6; x == c; x != c; };
    $display("ok=%0d", ok);
    $display("c=%0d x=%0d k.v=%0d", p.c, p.x, p.k.v);
    $display("l=%b", p.l);
    $display("d size=%0d", p.d.size());
    foreach (p.d[i]) $display("d[%0d]=%0d", i, p.d[i]);
    $display("parent pre=%0d post=%0d", p.pre, p.post);
    $display("child pre=%0d post=%0d", p.k.pre, p.k.post);
  end
endmodule
