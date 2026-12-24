// 7.12.2, 11.4.4: an unsigned element type is ordered by an unsigned comparison.
module top;
  logic [7:0] q[$] = '{8'd200, 8'd5, 8'd128, 8'd127};
  initial begin
    q.sort();
    $write("q:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
