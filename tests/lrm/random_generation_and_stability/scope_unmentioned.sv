// 18.12: every argument is a random variable, also one that the constraint block does
// not name. Every bit of such a one is seen as 1 and as 0.
module top;
  bit [31:0] a, b, seen_1, seen_0;
  int ok, ones;

  initial begin
    repeat (200) begin
      ok = std::randomize(a, b) with { a == 1; };
      if (ok == 1 && a == 1) ones++;
      seen_1 |= b;
      seen_0 |= ~b;
    end
    $display("%0d %h %h", ones, seen_1, seen_0);
  end
endmodule
