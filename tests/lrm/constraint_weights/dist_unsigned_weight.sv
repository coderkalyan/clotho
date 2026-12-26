// A weight is interpreted as unsigned: -1 of type int is 2**32-1, and the sum of two such
// weights is not reduced to 32 bits (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    int w = -1;
    constraint c { x dist {0 := w, 1 := w, 2 := 1}; }
  endclass

  C c;
  int count[4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    if (!near(count[0], 2000) || !near(count[1], 2000) || !near(count[2], 0)) ok = 0;
    if (count[3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
