// RANDOM && ERROR and RANDOM || ERROR are both ERROR, so the calls fail although
// some values of a[0] would decide the guard without a[2].
module top;
  class And;
    rand bit [1:0] a[2], x;
    int k = 2;
    constraint c { (a[0] == 1 && a[k] == 2) -> x == 3; }
  endclass

  class Or;
    rand bit [1:0] a[2], x;
    int k = 2;
    constraint c { (a[0] == 1 || a[k] == 2) -> x == 3; }
  endclass

  And c_and;
  Or c_or;
  int successes_and, successes_or;

  initial begin
    c_and = new;
    c_or = new;
    repeat (20) begin
      if (c_and.randomize() != 0) successes_and++;
      if (c_or.randomize() != 0) successes_or++;
    end
    $display("and: successes=%0d", successes_and);
    $display("or: successes=%0d", successes_or);
  end
endmodule
