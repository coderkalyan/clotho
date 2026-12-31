// Outside a foreach the size is a random variable, so a condition on it does not order it before
// the dist. Each size has its share of the legal combinations of size and x, and the weights
// apply only where the size is 1 (18.5.3, 18.5.7.1, 18.5.9).
module t;
  class C;
    rand bit pay[];
    rand bit [1:0] x;
    constraint k {
      pay.size() inside {[1:3]};
      if (pay.size() == 1) x dist {0 := 9, 1 := 1};
    }
  endclass

  C c;
  int size_count[4];
  int count[4][4];  // by size and x
  bit illegal, x_ok;

  // By the Hoeffding bound a count of 6000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 250 && n < expected + 250;
  endfunction

  // Two of the ten combinations have size 1, and four each have sizes 2 and 3. If the size were
  // chosen before x, each size would be expected 2000 times.
  initial begin
    c = new;
    repeat (6000) begin
      if (c.randomize() != 1) illegal = 1;
      else if (c.pay.size() < 1 || c.pay.size() > 3) illegal = 1;
      else begin
        size_count[c.pay.size()]++;
        count[c.pay.size()][c.x]++;
      end
    end
    if (count[1][2] != 0 || count[1][3] != 0) illegal = 1;
    if (illegal) $display("a call failed or broke a constraint");

    if (near(size_count[1], 1200) && near(size_count[2], 2400) && near(size_count[3], 2400))
      $display("sizes: ok");
    else $display("sizes: %0d %0d %0d, not about 1200 2400 2400",
                  size_count[1], size_count[2], size_count[3]);

    // x=1 is expected 120 times with a standard deviation of 11. By the Bernstein bound it is 80
    // away with probability below 5e-9.
    if (near(count[1][0], 1080) && count[1][1] > 40 && count[1][1] < 200)
      $display("x at size 1: ok");
    else $display("x at size 1: %0d %0d, not about 1080 120", count[1][0], count[1][1]);

    for (int s = 2; s <= 3; s++) begin
      x_ok = 1;
      for (int i = 0; i < 4; i++) if (!near(count[s][i], 600)) x_ok = 0;
      if (x_ok) $display("x at size %0d: ok", s);
      else $display("x at size %0d: %0d %0d %0d %0d, not about 600 each", s,
                    count[s][0], count[s][1], count[s][2], count[s][3]);
    end
  end
endmodule
