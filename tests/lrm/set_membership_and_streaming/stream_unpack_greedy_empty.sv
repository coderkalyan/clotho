// 11.4.14.4: when the fixed-size items use up the stream, the greedy item is resized to no elements.
module top;
  byte h;
  byte q [$] = '{8'h77, 8'h78};
  initial begin
    {>>{h, q}} = 8'h11;
    $display("h %h size %0d", h, q.size());
  end
endmodule
