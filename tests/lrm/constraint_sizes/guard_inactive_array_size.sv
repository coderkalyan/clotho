// The size of an array that is switched off is state, so a condition on it is a
// guard. While a has two elements, the size of q is not constrained and the queue
// keeps its two elements.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [7:0] q[$:7];
    constraint c { a.size() > 3 -> q.size() == 4; }
  endclass

  C c;
  int fails, wrong_size, resized;

  task run(int n, int size);
    c = new;
    c.a = new[n];
    c.a.rand_mode(0);
    c.q = {1, 2};
    fails = 0;
    wrong_size = 0;
    resized = 0;
    repeat (50) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != size) wrong_size++;
      if (c.a.size() != n) resized++;
    end
    $display("a.size()=%0d fails=%0d wrong_size=%0d a resized=%0d", n, fails, wrong_size,
             resized);
  endtask

  initial begin
    run(2, 2);
    run(5, 4);
  end
endmodule
