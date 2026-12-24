// 11.4.14.4: unpacking a range smaller than the array leaves its size and other elements alone.
module top;
  byte fixed [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  byte queue [$] = '{8'h11, 8'h22, 8'h33, 8'h44};
  initial begin
    {>>{fixed with [1:2]}} = 16'hAABB;
    $display("fixed %h %h %h %h", fixed[0], fixed[1], fixed[2], fixed[3]);
    {>>{queue with [1:2]}} = 16'hAABB;
    $display("queue size %0d", queue.size());
    foreach (queue[i]) $display("  %h", queue[i]);
  end
endmodule
