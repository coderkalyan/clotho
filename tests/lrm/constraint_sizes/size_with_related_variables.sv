// n < m does not mention the size, but takes part when the size is chosen. For
// size k there are 15 - k of the 120 pairs n < m with n == k. The call never fails:
// n = 15, which has no m, is not chosen. The elements do not weigh in.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [3:0] n, m;
    constraint c1 { a.size() == n; }
    constraint c2 { foreach (a[i]) a[i] < m; }
    constraint c3 { n < m; }
  endclass

  // more than 7 standard deviations from the mean
  function automatic bit is_far(int count, int mean);
    return (count - mean) * (count - mean) > 49 * mean;
  endfunction

  C c;
  int count[16];
  int fails, violations, wrong;

  initial begin
    c = new;
    repeat (12000) begin
      if (c.randomize() != 1) fails++;
      else begin
        if (c.a.size() != c.n || c.n >= c.m) violations++;
        else count[c.a.size()]++;
        for (int i = 0; i < c.a.size(); i++) if (c.a[i] >= c.m) violations++;
      end
    end
    foreach (count[k])
      if (is_far(count[k], 100 * (15 - k))) begin
        wrong++;
        $display("size %0d: %0d times, not about %0d", k, count[k], 100 * (15 - k));
      end
    $display("fails=%0d violations=%0d wrong=%0d", fails, violations, wrong);
  end
endmodule
