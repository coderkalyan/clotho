// An index expression can read another state array: lut[2] is 5 and lut[0] is 7.
module top;
  class C;
    rand bit [2:0] x;
    int lut[4] = '{7, 3, 5, 1};
    int idx[$] = {2, 0};
    constraint c { foreach (idx[i]) x != lut[idx[i]]; }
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
