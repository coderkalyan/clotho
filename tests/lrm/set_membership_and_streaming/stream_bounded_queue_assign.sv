// 11.4.14, 7.10.5: a bounded queue is filled as if it had no bound, then cut to it with a warning.
module top;
  byte q [$:1];
  initial begin
    q = {>>{32'h01020304}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
