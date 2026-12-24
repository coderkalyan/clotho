// 11.4.14: resizing a dynamic target does not disturb a source that reads the same variable.
module top;
  byte q [$] = '{8'h11, 8'h22};
  initial begin
    q = {>>{q}};
    $display("same size %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
    q = '{8'h11, 8'h22};
    q = {>>{q, q}};
    $display("packed %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
  end
endmodule
