// A soft dist and a soft constraint of lower priority both hold if they can, so x is always 5. If
// the lower one is discarded first, x has the weights of the dist (18.5.3, 18.5.13.2, the examples
// with x dist {5, 8}).
module t;
  class Both;
    rand int x;
    constraint first { soft x == 5; }
    constraint second { soft x dist {5, 8}; }
  endclass

  class Discarded;
    rand int x;
    constraint first { soft x == 5; }
    constraint second { disable soft x; soft x dist {5, 8}; }
  endclass

  Both b;
  Discarded d;
  int b_five, d_five, d_eight;
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    b = new;
    d = new;
    repeat (4000) begin
      if (b.randomize() != 1) failed = 1;
      if (b.x == 5) b_five++;
      if (d.randomize() != 1) failed = 1;
      if (d.x == 5) d_five++;
      if (d.x == 8) d_eight++;
    end
    if (failed) $display("a call failed");
    if (b_five == 4000) $display("both: ok");
    else $display("both: wrong");
    if (near(d_five, 2000) && d_five + d_eight == 4000) $display("discarded: ok");
    else $display("discarded: wrong");
  end
endmodule
