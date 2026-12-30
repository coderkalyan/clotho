// For i = 0 the guard refers to a[-1], but its other operand is false. The guard
// is then false, whichever operand is on the left. In the other iterations, a 3
// has to be followed by a 0.
module top;
  class ErrorRight;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) (i > 0 && a[i - 1] == 3) -> a[i] == 0; }
  endclass

  class ErrorLeft;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) (a[i - 1] == 3 && i > 0) -> a[i] == 0; }
  endclass

  ErrorRight r;
  ErrorLeft l;
  bit [15:0] seen_r[2], seen_l[2];  // indexed by {a[i], a[i + 1]}
  int fails_r, fails_l;

  initial begin
    r = new;
    l = new;
    repeat (2000) begin
      if (r.randomize() != 1) fails_r++;
      if (l.randomize() != 1) fails_l++;
      foreach (seen_r[i]) begin
        seen_r[i][{r.a[i], r.a[i + 1]}] = 1;
        seen_l[i][{l.a[i], l.a[i + 1]}] = 1;
      end
    end
    $display("right: fails=%0d seen=%b %b", fails_r, seen_r[0], seen_r[1]);
    $display("left: fails=%0d seen=%b %b", fails_l, seen_l[0], seen_l[1]);
  end
endmodule
