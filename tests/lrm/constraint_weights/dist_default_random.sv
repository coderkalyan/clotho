// If another item is a random variable, default leaves out the value that this variable gets in
// the same call (18.5.3, 18.3).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { x dist {y := 1, default :/ 1}; }
  endclass

  C c;
  int y_count[4];
  int same;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Each y allows all 4 values of x, so all y are equally probable. If default left out the value
  // that y had before the call, x would equal y in 2500 calls.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      y_count[c.y]++;
      if (c.x == c.y) same++;
    end
    foreach (y_count[i]) if (!near(y_count[i], 1000)) ok = 0;
    if (!near(same, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
