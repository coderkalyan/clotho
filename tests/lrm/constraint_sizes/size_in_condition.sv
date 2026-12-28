// Outside a loop, a size in a condition is a random variable, so the queue is
// resized. The 10 solutions are the sizes 0 to 3 with either n, and the sizes 4 and
// 5 with n = 1. If the condition read the current size, it would stay 5 and n
// would always be 1.
module top;
  class C;
    rand int q[$:4];
    rand bit n;
    constraint c { q.size() > 3 -> n == 1; }
  endclass

  // more than 7 standard deviations from the mean
  function automatic bit is_far(int count, int mean);
    return (count - mean) * (count - mean) > 49 * mean;
  endfunction

  C c;
  int count[6];
  int fails, violations, ones;

  initial begin
    c = new;
    c.q = {1, 2, 3, 4, 5};
    repeat (5000) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() > 5 || (c.q.size() > 3 && c.n == 0)) violations++;
      else count[c.q.size()]++;
      if (c.n == 1) ones++;
    end
    $display("fails=%0d violations=%0d", fails, violations);
    foreach (count[k])
      if (is_far(count[k], k > 3 ? 500 : 1000))
        $display("size %0d: %0d times, not about %0d", k, count[k], k > 3 ? 500 : 1000);
      else $display("size %0d: ok", k);
    if (is_far(ones, 3000)) $display("n = 1: %0d times, not about 3000", ones);
    else $display("n = 1: ok");
  end
endmodule
