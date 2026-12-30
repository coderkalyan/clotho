// The inner i ends with the inner loop; a[i] after it uses the outer i.
module top;
  class C;
    rand bit [2:0] x;
    int a[$] = {0, 7};
    int b[$] = {2, 3, 4};
    constraint c {
      foreach (a[i]) {
        foreach (b[i]) x != b[i];
        x != a[i];
      }
    }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
