// A string key indexes the array it comes from and another array.
// Key "a" gives x <= 6 and key "b" gives x >= 3.
module top;
  class C;
    rand bit [2:0] x;
    int low[string];
    int high[string];
    constraint c { foreach (low[k]) { x >= low[k]; x <= high[k]; } }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.low["a"] = 1;
    c.low["b"] = 3;
    c.high["a"] = 6;
    c.high["b"] = 7;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
