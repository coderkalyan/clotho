// solve s before d chooses s on its own, 0 and 1 equally often, and then d uniformly among the
// values that s allows. Without the ordering s is 1 in 1 of 5 solutions (18.5.9).
module t;
  class C;
    rand bit s;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
    constraint order { solve s before d; }
  endclass

  C c;
  int count[2][4];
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
      count[c.s][c.d]++;
    end
    foreach (count[i, j])
      if (i == 0) begin
        if (!near(count[i][j], 500)) ok = 0;
      end
      else if (j == 0) begin
        if (!near(count[i][j], 2000)) ok = 0;
      end
      else if (count[i][j] != 0) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
