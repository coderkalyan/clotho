// Ruling on 11.4.14.3: an unpack writes the entries an associative array has, in index order; the array is never greedy.
module top;
  byte aa [string];
  byte q [$];
  initial begin
    aa["b"] = 0;
    aa["a"] = 0;
    {>>{aa}} = 16'h0102;
    $display("alone %0d: %h %h", aa.num(), aa["a"], aa["b"]);
    {>>{aa, q}} = 32'h03040506;
    $display("with a queue %0d: %h %h", aa.num(), aa["a"], aa["b"]);
    $display("queue %0d: %h %h", q.size(), q[0], q[1]);
  end
endmodule
