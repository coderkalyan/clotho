// Nested loops over one array compare every pair of elements. The solutions are
// the 24 permutations of 0 to 3.
module top;
  class C;
    rand bit [1:0] a[4];
    constraint c {
      foreach (a[i]) foreach (a[j]) i < j -> a[i] != a[j];
    }
  endclass

  C c;
  bit seen[256];
  bit [3:0] used;
  int fails, repeated, solutions;

  initial begin
    c = new;
    repeat (1500) begin
      if (c.randomize() != 1) fails++;
      used = 0;
      foreach (c.a[i]) used[c.a[i]] = 1;
      if (used != 4'b1111) repeated++;
      seen[{c.a[0], c.a[1], c.a[2], c.a[3]}] = 1;
    end
    foreach (seen[s]) if (seen[s]) solutions++;
    $display("fails=%0d repeated=%0d solutions=%0d", fails, repeated, solutions);
  end
endmodule
