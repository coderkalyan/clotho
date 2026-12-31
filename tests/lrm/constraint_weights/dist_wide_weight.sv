// A weight can be any integral expression, also one of more than 64 bits. The low 64 bits of
// both weights are 0 here (18.5.3).
module t;
  class C;
    rand bit x;
    bit [99:0] w = 100'h1 << 80;
    constraint c { x dist {0 := w, 1 := 3 * w}; }
  endclass

  C c;
  int count[2];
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
    if (!near(count[0], 1000) || !near(count[1], 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
