// 11.4.14: a dynamic target is resized, up or down, to the elements that hold the stream.
module top;
  logic [15:0] b = 16'hAABB;
  byte none [$];
  byte d [];
  byte q [$] = '{1, 2, 3, 4, 5};
  initial begin
    d = {>>{b}};
    $display("filled exactly %0d: %h %h", d.size(), d[0], d[1]);
    q = {>>{b}};
    $display("shrunk to %0d: %h %h", q.size(), q[0], q[1]);
    q = {>>{none}};
    $display("emptied to %0d", q.size());
  end
endmodule
