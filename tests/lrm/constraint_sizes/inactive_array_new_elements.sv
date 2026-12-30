// new[] keeps the mode of the elements that it retains and makes the elements that
// it adds active, also after the whole array was switched off. d[0] and d[1] keep
// their values, and d[2] and d[3] are random.
module top;
  class C;
    rand bit [1:0] d[];
  endclass

  C c;
  bit [3:0] seen[4];
  int fails;

  initial begin
    c = new;
    c.d = '{1, 2};
    c.d.rand_mode(0);
    c.d = new[4](c.d);
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.d[i]] = 1;
    end
    $display("fails=%0d size=%0d", fails, c.d.size());
    foreach (seen[i]) $display("  d[%0d]=%b", i, seen[i]);
  end
endmodule
