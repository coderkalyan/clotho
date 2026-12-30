// A queue declared with [$:7] can have 0 to 8 elements. Only those sizes are
// chosen, each with the probability 1/9, and n always equals the size.
module top;
  class C;
    rand int q[$:7];
    rand int n;
    constraint c { q.size() == n; }
  endclass

  // Each size is expected 1000 times with a standard deviation of 30, so 780 to
  // 1220 is more than 7 standard deviations on each side.
  C c;
  int count[9];
  int fails, wrong_size;

  initial begin
    c = new;
    repeat (9000) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != c.n || c.q.size() > 8) wrong_size++;
      else count[c.q.size()]++;
    end
    $display("fails=%0d wrong_size=%0d", fails, wrong_size);
    foreach (count[k])
      if (count[k] > 780 && count[k] < 1220) $display("size %0d: ok", k);
      else $display("size %0d: %0d times, not about 1000", k, count[k]);
  end
endmodule
