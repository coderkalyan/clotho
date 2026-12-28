// The handle h is not rand, so the array in its object is state for this call,
// although the array is declared rand: h.a keeps 1 and 2, and x avoids them.
module top;
  class Inner;
    rand bit [1:0] a[2];
  endclass

  class Outer;
    Inner h;
    rand bit [1:0] x;
    constraint c { foreach (h.a[i]) x != h.a[i]; }
    function new();
      h = new;
    endfunction
  endclass

  Outer o;
  bit [3:0] seen_x, seen_a[2];
  int fails;

  initial begin
    o = new;
    o.h.a = '{1, 2};
    repeat (400) begin
      if (o.randomize() != 1) fails++;
      seen_x[o.x] = 1;
      foreach (seen_a[i]) seen_a[i][o.h.a[i]] = 1;
    end
    $display("fails=%0d x=%b", fails, seen_x);
    foreach (seen_a[i]) $display("h.a[%0d]=%b", i, seen_a[i]);
  end
endmodule
