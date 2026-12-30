// 11.4.14: resizing a dynamic target does not disturb a source that reads the same variable.
module top;
  byte q [$] = '{8'h11, 8'h22};
  byte d [];
  task automatic show(string name);
    $write("%s %0d:", name, d.size());
    foreach (d[i]) $write(" %h", d[i]);
    $write("\n");
  endtask
  initial begin
    q = {>>{q}};
    $display("same size %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
    q = '{8'h11, 8'h22};
    q = {>>{q, q}};
    $display("packed %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
    // A dynamic array grows and shrinks to the stream, after the stream is formed.
    d = '{8'h11, 8'h22};
    d = {>>{d, 8'h33}};
    show("grown");
    d = {>>{d[2], d[0]}};
    show("shrunk");
  end
endmodule
