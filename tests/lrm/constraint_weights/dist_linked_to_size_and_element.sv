// A dist variable that is tied to the size and to an element keeps its weights over all calls.
// The weights are not applied again at the chosen size (18.5.3, 18.5.7.1, 18.5.9).
module t;
  class C;
    rand bit pay[];
    rand bit [1:0] x;
    constraint k {
      pay.size() inside {[1:3]};
      x dist {0 := 1, 1 := 1, 2 := 1};
      x < pay.size();
      foreach (pay[i]) if (i == 0) pay[i] == x[0];
    }
  endclass

  C c;
  int x_count[4], size_count[4];
  int count[4][4];  // by size and x
  int second_ones;
  bit illegal;

  // By the Hoeffding bound a count of 9000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 300 && n < expected + 300;
  endfunction

  // Each x has probability 1/3, and the sizes above x are equally likely for it. With 1:1:1 applied
  // again at each size, x would be 0, 1 and 2 about 4083, 3083 and 1833 times.
  initial begin
    c = new;
    repeat (9000) begin
      if (c.randomize() != 1) illegal = 1;
      else if (c.pay.size() < 1 || c.pay.size() > 3) illegal = 1;
      else begin
        if (c.x >= c.pay.size() || c.pay[0] != c.x[0]) illegal = 1;
        x_count[c.x]++;
        size_count[c.pay.size()]++;
        count[c.pay.size()][c.x]++;
        if (c.pay.size() > 1) if (c.pay[1]) second_ones++;
      end
    end
    if (illegal) $display("a call failed or broke a constraint");

    if (near(x_count[0], 3000) && near(x_count[1], 3000) && near(x_count[2], 3000))
      $display("x: ok");
    else $display("x: %0d %0d %0d, not about 3000 each", x_count[0], x_count[1], x_count[2]);

    if (near(size_count[1], 1000) && near(size_count[2], 2500) && near(size_count[3], 5500))
      $display("sizes: ok");
    else $display("sizes: %0d %0d %0d, not about 1000 2500 5500",
                  size_count[1], size_count[2], size_count[3]);

    if (near(count[2][0], 1000) && near(count[2][1], 1500)) $display("x at size 2: ok");
    else $display("x at size 2: %0d %0d, not about 1000 1500", count[2][0], count[2][1]);

    if (near(count[3][0], 1000) && near(count[3][1], 1500) && near(count[3][2], 3000))
      $display("x at size 3: ok");
    else $display("x at size 3: %0d %0d %0d, not about 1000 1500 3000",
                  count[3][0], count[3][1], count[3][2]);

    // 8000 calls are expected to have a second element.
    if (near(second_ones, 4000)) $display("unconstrained element: ok");
    else $display("unconstrained element: 1 in %0d calls, not about 4000", second_ones);
  end
endmodule
