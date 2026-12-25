// 7.12.2, 11.6.1: the key has the width of the with expression, here 8 bits, so 255+1 is 0.
module top;
  logic [7:0] q[$] = '{8'd3, 8'd255, 8'd7};
  initial begin
    q.sort() with (item + 8'd1);
    $write("q:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
