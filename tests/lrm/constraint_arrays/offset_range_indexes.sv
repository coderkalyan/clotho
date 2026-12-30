// A constant index and a state index both count in the declared range 5 to 3.
// No constraint refers to a[4].
module top;
  class C;
    rand bit [2:0] a[5:3];
    int k = 3;
    constraint c {
      a[5] == 6;
      a[k] == 2;
    }
  endclass

  C c;
  bit [7:0] seen[5:3];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    $display("a[5] seen=%b", seen[5]);
    $display("a[4] seen=%b", seen[4]);
    $display("a[3] seen=%b", seen[3]);
  end
endmodule
