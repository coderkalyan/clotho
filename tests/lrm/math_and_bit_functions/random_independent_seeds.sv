// 20.14.1, 20.14.2: the value depends on the seed alone, so two seeds give
// two streams that neither each other nor an unseeded $random disturbs.
module top;
  int seeds [2];
  int a, b, other;
  initial begin
    seeds[0] = 1;
    seeds[1] = 0;
    repeat (2) begin
      a = $random(seeds[0]);
      other = $random;
      b = $random(seeds[1]);
      $display("%0d %0d", a, b);
    end
  end
endmodule
