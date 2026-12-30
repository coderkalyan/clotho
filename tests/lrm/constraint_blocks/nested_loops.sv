// The inner body runs for every pair: the sums are 1, 2, 3, 5, 6 and 7.
module top;
  class C;
    rand bit [2:0] x;
    int a[$] = {0, 4};
    int b[$] = {1, 2, 3};
    constraint c { foreach (a[i]) foreach (b[j]) x != a[i] + b[j]; }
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
