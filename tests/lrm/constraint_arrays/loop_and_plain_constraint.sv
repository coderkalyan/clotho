// a[1] is reached by a loop, by a constant index and by a state variable. All
// three are the same variable: a[1] > 1, a[1] < 4 and a[1] != 3 leave 2.
module top;
  class C;
    rand bit [2:0] a[4];
    int k = 1;
    constraint c {
      foreach (a[i]) a[i] > i;
      a[1] < 4;
      a[k] != 3;
    }
  endclass

  C c;
  bit [7:0] seen[4];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
