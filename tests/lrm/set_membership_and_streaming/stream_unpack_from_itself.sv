// 11.4.14.3, 11.4.14.4: resizing a queue that is a target does not disturb the source, the same queue.
module top;
  byte q [$] = '{8'h22, 8'h11, 8'h22, 8'h11};
  byte h;
  initial begin
    {>>{h, q}} = q;
    $display("unpacked %h and %0d", h, q.size());
    foreach (q[i]) $display("  %h", q[i]);
  end
endmodule
