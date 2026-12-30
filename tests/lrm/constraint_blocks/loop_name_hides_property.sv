// In the loop, i is the loop variable (0 to 2); outside it, the property.
module top;
  class C;
    rand bit [2:0] x, i;
    bit q[$] = {0, 0, 0};
    constraint c {
      foreach (q[i]) x != i;
      i == 6;
    }
  endclass

  C c;
  bit [7:0] seen_x, seen_i;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen_x[c.x] = 1;
      seen_i[c.i] = 1;
    end
    $display("fails=%0d x=%b i=%b", fails, seen_x, seen_i);
  end
endmodule
