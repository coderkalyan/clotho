// Two contained objects of one class are solved together with the constraint that
// relates their arrays. Each has its own elements and its own bound: p.a[i] >= 0,
// q.a[i] >= 2 and p.a[i] < q.a[i].
module top;
  class Inner;
    rand bit [1:0] a[2];
    bit [1:0] low;
    constraint c { foreach (a[i]) a[i] >= low; }
  endclass

  class Outer;
    rand Inner p, q;
    constraint c { foreach (p.a[i]) p.a[i] < q.a[i]; }
    function new();
      p = new;
      q = new;
    endfunction
  endclass

  Outer o;
  bit [15:0] seen[2];  // indexed by {p.a[i], q.a[i]}
  int fails;

  initial begin
    o = new;
    o.p.low = 0;
    o.q.low = 2;
    repeat (600) begin
      if (o.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][{o.p.a[i], o.q.a[i]}] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("%0d: seen=%b", i, seen[i]);
  end
endmodule
