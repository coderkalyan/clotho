// Both operands of the index expression have 2 bits, so 3 + 1 wraps to 0 and
// selects a[0]. With more bits the index would be 4, which is past the end.
module top;
  class C;
    rand bit [1:0] a[4];
    bit [1:0] k = 3;
    constraint c { a[k + 2'd1] == 3; }
  endclass

  C c;
  bit [3:0] seen[4];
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
