// An inactive variable in a weight is a state variable: it keeps its value, and that value is the
// weight (18.5.3, 18.8).
module t;
  class C;
    rand bit [1:0] w;
    rand bit x;
    constraint c { x dist {0 := w, 1 := 1}; }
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
    c.w.rand_mode(0);
    c.w = 3;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1 || c.w != 3) ok = 0;
      count[c.x]++;
    end
    if (!near(count[0], 3000) || !near(count[1], 1000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
