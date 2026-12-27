// m = 1 needs x > 4 (first loop) and m = 0 needs x < 2 (second loop).
module top;
  class C;
    rand bit m;
    rand bit [2:0] x;
    int a[$] = {2, 4, 3};
    int b[$] = {3, 2, 5};
    constraint c {
      if (m) foreach (a[i]) x > a[i];
      else foreach (b[i]) x < b[i];
    }
  endclass

  C c;
  bit [15:0] seen;  // indexed by {m, x}
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[{c.m, c.x}] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
