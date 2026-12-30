// An element of enum type takes named values only (1, 4 and 6), whether a
// constraint refers to it or not. a[3] is in no constraint.
module top;
  typedef enum bit [2:0] {A = 1, B = 4, C = 6} letter_t;

  class Pick;
    rand letter_t a[4];
    constraint c {
      foreach (a[i]) (i > 0 && i < 3) -> a[i] != a[i - 1];
      a[2] != B;
    }
  endclass

  Pick c;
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
