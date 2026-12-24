// 9.2.2.2.1, 11.5.3: the longest static prefix of m[P] is m[P], so the other
// elements are not in the list.
module top;
  localparam int P = 2;
  int m [4];
  int y;

  always_comb begin
    y = m[P];
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #1 m[1] = 5;
    #1 m[2] = 5;
  end
endmodule
