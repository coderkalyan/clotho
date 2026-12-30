// A rand variable that is missing from the argument list is state for that call, so
// a condition on it is a guard. The queue is listed, and its size could be random.
// While the variable is 0, the size is not constrained and the queue keeps its two
// elements.
module top;
  class C;
    rand bit on;
    rand bit [7:0] q[$:7];
    constraint c { on -> q.size() == 4; }
  endclass

  C c;
  int fails, wrong_size, changes;

  task run(bit on, int size);
    c.on = on;
    c.q = {1, 2};
    fails = 0;
    wrong_size = 0;
    changes = 0;
    repeat (50) begin
      if (c.randomize(q) != 1) fails++;
      if (c.q.size() != size) wrong_size++;
      if (c.on != on) changes++;
    end
    $display("on=%0d fails=%0d wrong_size=%0d changes=%0d", on, fails, wrong_size, changes);
  endtask

  initial begin
    c = new;
    run(0, 2);
    run(1, 4);
  end
endmodule
