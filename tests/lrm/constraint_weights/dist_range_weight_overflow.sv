// The weight of a range with := is its size times the weight. It is not reduced to the width of
// the weight: 4 * 2**30 is 2**32 and not 0 (18.5.3).
module t;
  class C;
    rand bit [2:0] x;
    int w = 32'h4000_0000;
    constraint c { x dist {[0:3] := w, 4 := w}; }
  endclass

  C c;
  int count[8];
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
    foreach (count[i])
      if (i <= 4) begin
        if (!near(count[i], 800)) ok = 0;
      end
      else if (count[i] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
