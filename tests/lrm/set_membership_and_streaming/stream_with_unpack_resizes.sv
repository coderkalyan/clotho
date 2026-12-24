// 11.4.14.4: a variable-size target is resized until it contains the range, keeping its elements.
module top;
  byte d [];
  byte q [$] = '{8'h11, 8'h22};
  initial begin
    {>>{d with [0 +: 3]}} = 24'hAABBCC;
    $display("empty array to %0d", d.size());
    foreach (d[i]) $display("  %h", d[i]);
    {>>{q with [2:3]}} = 16'hDDEE;
    $display("queue of 2 to %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
  end
endmodule
