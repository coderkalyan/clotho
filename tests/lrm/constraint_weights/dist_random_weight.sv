// A weight can be a random variable. For each value it gets, x follows the resulting weights, and
// all legal combinations of w and x count the same for how often w has a value (18.5.3, 18.5.9).
module t;
  class C;
    rand bit [1:0] w;
    rand bit x;
    constraint c { x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int count[4][2];
  int total[4];
  bit failed, x_ok, w_ok;

  // By the Hoeffding bound a count of 14000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 375 && n < expected + 375;
  endfunction

  // Only w=0 x=0 is illegal, so w is 0 in 1/7 and has each other value in 2/7. If w were chosen
  // before x, it would be 0 in 1/4.
  initial begin
    c = new;
    repeat (14000) begin
      if (c.randomize() != 1) failed = 1;
      count[c.w][c.x]++;
      total[c.w]++;
    end
    if (failed) $display("a call failed");
    x_ok = count[0][0] == 0;
    foreach (total[i]) if (!near(count[i][0], total[i] * i / (i + 1))) x_ok = 0;
    w_ok = near(total[0], 2000);
    foreach (total[i]) if (i > 0 && !near(total[i], 4000)) w_ok = 0;
    if (x_ok) $display("x for each w: ok");
    else $display("x for each w: wrong");
    if (w_ok) $display("w: ok");
    else $display("w: wrong");
  end
endmodule
