// The array is in list[1], but list has one element. That is an evaluation
// error, not an empty array.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg list[$];
    constraint c { foreach (list[1].q[i]) x != i; }
  endclass

  C c;
  Cfg cfg;
  int successes, changes;

  initial begin
    c = new;
    cfg = new;
    c.list.push_back(cfg);
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
