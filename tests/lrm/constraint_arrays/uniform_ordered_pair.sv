// a[0] < a[1] has six solutions, which are equally probable. If a[0] were chosen
// first, {2, 3} would occur in a third of the calls.
module top;
  class C;
    rand bit [1:0] a[2];
    constraint c { foreach (a[i]) i > 0 -> a[i] > a[i - 1]; }
  endclass

  // Each solution is expected 1000 times with a standard deviation of 29, so 800
  // to 1200 is almost 7 standard deviations on each side.
  C c;
  int count[16];  // indexed by {a[0], a[1]}
  int fails, legal, wrong;

  initial begin
    c = new;
    repeat (6000) begin
      if (c.randomize() != 1) fails++;
      count[{c.a[0], c.a[1]}]++;
    end
    foreach (count[s])
      if (count[s] != 0) begin
        legal++;
        if (count[s] < 800 || count[s] > 1200) wrong++;
      end
    $display("fails=%0d solutions=%0d wrong=%0d", fails, legal, wrong);
  end
endmodule
