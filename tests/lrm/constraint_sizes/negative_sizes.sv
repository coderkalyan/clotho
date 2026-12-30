// A size is never negative, so n can only be 0 to 3, each with the probability
// 1/4. No call fails, and no negative n goes with an empty array.
module top;
  class C;
    rand bit [7:0] d[];
    rand byte n;
    constraint c { d.size() == n; n inside {[-3:3]}; }
  endclass

  // Each size is expected 1000 times with a standard deviation of 27, so 800 to
  // 1200 is more than 7 standard deviations on each side.
  C c;
  int count[4];
  int fails, wrong_size;

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() != c.n || c.d.size() > 3) wrong_size++;
      else count[c.d.size()]++;
    end
    $display("fails=%0d wrong_size=%0d", fails, wrong_size);
    foreach (count[k])
      if (count[k] > 800 && count[k] < 1200) $display("size %0d: ok", k);
      else $display("size %0d: %0d times, not about 1000", k, count[k]);
  end
endmodule
