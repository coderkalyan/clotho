// Indices come from the declared range [5:3]; the sums are 7, 6 and 4.
module top;
  class C;
    rand bit [2:0] x;
    int f[5:3] = '{2, 2, 1};
    constraint c { foreach (f[i]) x != f[i] + i; }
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
