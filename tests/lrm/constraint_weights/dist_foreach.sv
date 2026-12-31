// A dist in a foreach gives each element its own weights, which can use the loop variable. The
// elements are not related, so they are independent of each other (18.5.3, 18.5.7.1, 18.5.9).
module t;
  class C;
    rand bit a[3];
    constraint c { foreach (a[i]) a[i] dist {0 := 1, 1 := 1 + 2 * i}; }
  endclass

  C c;
  int count[3];
  int pairs[2][2];
  bit weights_ok, pairs_ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The elements are 1 in 1/2, 3/4 and 5/6 of the calls. If one random number selected the items of
  // all elements, a[0]=1 a[1]=0 or a[0]=0 a[1]=1 would be too rare.
  initial begin
    c = new;
    weights_ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) weights_ok = 0;
      foreach (count[i]) if (c.a[i]) count[i]++;
      pairs[c.a[0]][c.a[1]]++;
    end
    if (!near(count[0], 2000) || !near(count[1], 3000) || !near(count[2], 3333)) weights_ok = 0;
    pairs_ok = near(pairs[0][0], 500) && near(pairs[0][1], 1500)
        && near(pairs[1][0], 500) && near(pairs[1][1], 1500);
    if (weights_ok) $display("weights: ok");
    else $display("weights: wrong");
    if (pairs_ok) $display("pairs: ok");
    else $display("pairs: wrong");
  end
endmodule
