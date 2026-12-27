// Casts (6.24.1). A size cast truncates: 2'(b) == 2'd3 holds for the 3-bit b with its two low bits
// 11, so b is 3 or 7. A signedness cast: signed'(a) == -2'sd1 holds for the 2-bit a that reads as -1,
// which is 3.
module t;
  class Size;
    rand bit [2:0] b;
    constraint c { 2'(b) == 2'd3; }
  endclass

  class Sign;
    rand bit [1:0] a;
    constraint c { signed'(a) == -2'sd1; }
  endclass

  initial begin
    Size z = new;
    Sign g = new;
    bit s[8], t[4];
    repeat (1000) begin
      if (z.randomize()) s[z.b] = 1;
      if (g.randomize()) t[g.a] = 1;
    end
    $write("size:");
    foreach (s[i]) if (s[i]) $write(" %0d", i);
    $write("\nsign:");
    foreach (t[i]) if (t[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
