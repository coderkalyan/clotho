// A bit-select and a part-select of an element constrain only those bits.
// a[0] and a[2] are even, a[1] is odd, and the upper bits of a[2] are not 3.
module top;
  class C;
    rand bit [2:0] a[3];
    constraint c {
      foreach (a[i]) a[i][0] == i % 2;
      a[2][2:1] != 3;
    }
  endclass

  C c;
  bit [7:0] seen[3];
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
