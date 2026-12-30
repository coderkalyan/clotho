// The elements of an array that is switched off are state, so a condition on one of
// them is a guard. While flags[1] is 0, the size of q is not constrained and the
// queue keeps its two elements.
module top;
  class C;
    rand bit flags[];
    rand bit [7:0] q[$:7];
    constraint c { flags[1] -> q.size() == 4; }
  endclass

  C c;
  int fails, wrong_size, changes;

  task run(bit on, int size);
    c = new;
    c.flags = '{1'b1, on};
    c.flags.rand_mode(0);
    c.q = {1, 2};
    fails = 0;
    wrong_size = 0;
    changes = 0;
    repeat (50) begin
      if (c.randomize() != 1) fails++;
      if (c.q.size() != size) wrong_size++;
      if (c.flags.size() != 2 || c.flags[0] != 1 || c.flags[1] != on) changes++;
    end
    $display("flags[1]=%0d fails=%0d wrong_size=%0d changes=%0d", on, fails, wrong_size,
             changes);
  endtask

  initial begin
    run(0, 2);
    run(1, 4);
  end
endmodule
