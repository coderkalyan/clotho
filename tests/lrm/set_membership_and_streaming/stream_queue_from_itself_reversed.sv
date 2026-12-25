// 11.4.14, 11.4.14.2: a queue can be the target of a re-ordered stream of itself.
module top;
  byte q [$] = '{8'h11, 8'h22};
  initial begin
    q = {<<byte{q, q}};
    $display("packed %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
  end
endmodule
