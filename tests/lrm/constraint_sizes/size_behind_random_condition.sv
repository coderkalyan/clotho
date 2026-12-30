// The size is constrained also when the random condition b is 0. There are 7
// solutions: size 3 with b = 1, and the sizes 0 to 5 with b = 0. If the queue kept
// its size for b = 0, only the sizes 2 and 3 would occur.
module top;
  class C;
    rand int q[$:4];
    rand bit b;
    constraint c { b -> q.size() == 3; }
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
    c.q = {1, 2};
    repeat (7000) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() > 5 || (c.b == 1 && c.q.size() != 3)) violations++;
      else count[c.q.size()]++;
      if (c.b == 1) ones++;
    end
    $display("fails=%0d violations=%0d", fails, violations);
    foreach (count[k])
      if (is_far(count[k], k == 3 ? 2000 : 1000))
        $display("size %0d: %0d times, not about %0d", k, count[k], k == 3 ? 2000 : 1000);
      else $display("size %0d: ok", k);
    if (is_far(ones, 1000)) $display("b = 1: %0d times, not about 1000", ones);
    else $display("b = 1: ok");
  end
endmodule
