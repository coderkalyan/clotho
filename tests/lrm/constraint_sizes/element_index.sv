// A constant and a state variable select elements of an array whose size is not
// constrained. The index k is read in each call. The element that no constraint
// refers to is random too, and the array keeps its size.
module top;
  class C;
    int k;
    rand bit [1:0] d[];
    constraint c { d[0] < 2; d[k] == 3; }
  endclass

  C c;
  bit [3:0] seen[3];
  int fails;

  initial begin
    c = new;
    c.d = new[3];
    for (int k = 1; k < 3; k++) begin
      c.k = k;
      fails = 0;
      foreach (seen[i]) seen[i] = 0;
      repeat (200) begin
        if (c.randomize() != 1) fails++;
        foreach (seen[i]) seen[i][c.d[i]] = 1;
      end
      $display("k=%0d fails=%0d size=%0d", k, fails, c.d.size());
      foreach (seen[i]) $display("  d[%0d]=%b", i, seen[i]);
    end
  end
endmodule
