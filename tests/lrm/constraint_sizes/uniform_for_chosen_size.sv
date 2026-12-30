// Size 1 goes with n = 1, 2, 3 and size 2 with n = 2, 3, so the sizes have the
// probabilities 3/5 and 2/5. Given the size, all combinations of n and elements
// are equally probable:
//   size 1: 1, 2 and 3 combinations for n = 1, 2, 3
//   size 2: 4 and 9 combinations for n = 2, 3
module top;
  class C;
    rand bit [1:0] a[], n;
    constraint sizes { a.size() inside {[1:2]}; n >= a.size(); }
    constraint elements { foreach (a[i]) a[i] < n; }
  endclass

  // more than 7 standard deviations from the mean
  function automatic bit is_far(int count, int mean);
    return (count - mean) * (count - mean) > 49 * mean;
  endfunction

  C c;
  int count[3][4];
  int fails, others;

  task check(int size, int n, int mean);
    if (is_far(count[size][n], mean))
      $display("size %0d n %0d: %0d times, not about %0d", size, n, count[size][n], mean);
    else
      $display("size %0d n %0d: ok", size, n);
  endtask

  initial begin
    c = new;
    repeat (7800) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() < 1 || c.a.size() > 2 || c.n < c.a.size()) others++;
      else count[c.a.size()][c.n]++;
    end
    $display("fails=%0d others=%0d", fails, others);
    check(1, 1, 780);
    check(1, 2, 1560);
    check(1, 3, 2340);
    check(2, 2, 960);
    check(2, 3, 2160);
  end
endmodule
