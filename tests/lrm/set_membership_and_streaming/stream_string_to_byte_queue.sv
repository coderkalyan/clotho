// 11.4.14, 6.24.3: a string operand sizes a dynamic target by its length at run time.
module top;
  string hi = "hi";
  byte q [$];
  initial begin
    q = {>>{hi}};
    $display("byte queue %0d %h %h", q.size(), q[0], q[1]);
  end
endmodule
