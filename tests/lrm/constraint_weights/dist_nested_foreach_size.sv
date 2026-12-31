// A dist in nested foreach loops beside a dist on the size of an array: the elements take their
// values from the list of their dist, and the sizes have their weights of 1 to 3 (18.5.3,
// 18.5.7.1).
module t;
  class C;
    rand bit [3:0] q[$];
    bit [1:0] g[2][2];
    constraint s { q.size() dist {1 := 1, 2 := 3}; }
    constraint n {
      foreach (g[i, k])
        foreach (q[j]) q[j] dist {[0:3] := 1, 9 := 1};
    }
  endclass

  C c;
  int one;
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.q.size() == 1) one++;
      else if (c.q.size() != 2) failed = 1;
      foreach (c.q[j]) if (!(c.q[j] inside {[0:3], 9})) failed = 1;
    end
    if (failed) $display("elements: wrong");
    else $display("elements: ok");
    if (one > 800 && one < 1200) $display("sizes: ok");
    else $display("sizes: wrong %0d", one);
  end
endmodule
