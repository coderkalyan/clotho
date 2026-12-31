// A dist in the block of std::randomize() with has the weights it has in a class (18.5.3, 18.12.1).
module t;
  bit [3:0] x, y;
  int n0, n9;
  initial begin
    repeat (400) begin
      if (std::randomize(x, y) with { x dist {0 := 1, 9 := 3}; y == x; } != 1) $display("failed");
      if (x == 0) n0++;
      if (x == 9) n9++;
      if (y != x) $display("y differs");
    end
    if (n0 > 40 && n0 < 180 && n9 > 220 && n9 < 380 && n0 + n9 == 400) $display("weights: ok");
    else $display("weights: wrong %0d %0d", n0, n9);
  end
endmodule
