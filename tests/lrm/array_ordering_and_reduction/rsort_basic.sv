// 7.12.2: rsort() sorts in descending order, the most negative value last.
module top;
  byte q[$] = '{5, -128, 7, -1};
  initial begin
    q.rsort();
    $write("q:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
