// The loops of both contained objects apply, each to its own queue and x.
module top;
  class Inner;
    rand bit [2:0] x;
    int q[$];
    constraint c { foreach (q[i]) x != q[i]; }
  endclass

  class Outer;
    rand Inner a, b;
    function new();
      a = new;
      b = new;
    endfunction
  endclass

  Outer o;
  bit [7:0] seen_a, seen_b;
  int fails;

  initial begin
    o = new;
    o.a.q = {1, 2};
    o.b.q = {4, 5, 6};
    repeat (400) begin
      if (o.randomize() != 1) fails++;
      seen_a[o.a.x] = 1;
      seen_b[o.b.x] = 1;
    end
    $display("fails=%0d a=%b b=%b", fails, seen_a, seen_b);
  end
endmodule
