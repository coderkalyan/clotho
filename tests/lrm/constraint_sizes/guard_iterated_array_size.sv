// In a loop over a, the size of a is state, so a condition on it is a guard. While a
// has two elements, the size of b is not constrained and b keeps its three
// elements, whether or not it has a bound. The loop does not make the size of a
// random either.
module top;
  class Bounded;
    rand bit [7:0] a[];
    rand bit [7:0] b[$:7];
    constraint c { foreach (a[i]) a.size() > 3 -> b.size() == 5; }
  endclass

  class Unbounded;
    rand bit [7:0] a[];
    rand bit [7:0] b[];
    constraint c { foreach (a[i]) a.size() > 3 -> b.size() == 5; }
  endclass

  Bounded bounded;
  Unbounded unbounded;
  int fails, wrong_size, resized;

  task run_bounded(int n, int size);
    bounded = new;
    bounded.a = new[n];
    bounded.b = {1, 2, 3};
    fails = 0;
    wrong_size = 0;
    resized = 0;
    repeat (50) begin
      if (bounded.randomize() != 1) fails++;
      if (bounded.b.size() != size) wrong_size++;
      if (bounded.a.size() != n) resized++;
    end
    $display("bounded, a.size()=%0d fails=%0d wrong_size=%0d a resized=%0d", n, fails,
             wrong_size, resized);
  endtask

  task run_unbounded(int n, int size);
    unbounded = new;
    unbounded.a = new[n];
    unbounded.b = new[3];
    fails = 0;
    wrong_size = 0;
    resized = 0;
    repeat (50) begin
      if (unbounded.randomize() != 1) fails++;
      if (unbounded.b.size() != size) wrong_size++;
      if (unbounded.a.size() != n) resized++;
    end
    $display("unbounded, a.size()=%0d fails=%0d wrong_size=%0d a resized=%0d", n, fails,
             wrong_size, resized);
  endtask

  initial begin
    run_bounded(2, 3);
    run_bounded(4, 5);
    run_unbounded(2, 3);
    run_unbounded(4, 5);
  end
endmodule
