// disable soft before a soft dist discards the soft constraint that would select one of its
// values, so the weights hold (18.5.13.2, the example with block B2).
module t;
  class B;
    rand int x;
    constraint B1 { soft x == 5; }
    constraint B2 { disable soft x; soft x dist {5, 8}; }
  endclass

  B b;
  int count_5, count_8;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    b = new;
    ok = 1;
    repeat (4000) begin
      if (b.randomize() != 1) ok = 0;
      if (b.x == 5) count_5++;
      else if (b.x == 8) count_8++;
      else ok = 0;
    end
    if (!near(count_5, 2000) || !near(count_8, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
