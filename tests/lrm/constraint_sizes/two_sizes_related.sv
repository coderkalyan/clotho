// The sizes of two arrays are chosen together. The five ways to divide 4 elements
// are equally probable. If a were sized without regard to b, the call could fail.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [7:0] b[$];
    constraint c { a.size() + b.size() == 4; }
  endclass

  // Each size is expected 1000 times with a standard deviation of 28, so 800 to
  // 1200 is more than 7 standard deviations on each side.
  C c;
  int count[5];
  int fails, wrong_size;

  initial begin
    c = new;
    repeat (5000) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() > 4 || c.a.size() + c.b.size() != 4) wrong_size++;
      else count[c.a.size()]++;
    end
    $display("fails=%0d wrong_size=%0d", fails, wrong_size);
    foreach (count[k])
      if (count[k] > 800 && count[k] < 1200) $display("%0d + %0d: ok", k, 4 - k);
      else $display("%0d + %0d: %0d times, not about 1000", k, 4 - k, count[k]);
  end
endmodule
