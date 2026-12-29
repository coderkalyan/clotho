// 11.4.14.4: in a fixed-size array of queues, the first queue is the greedy item and the next is left empty.
module top;
  byte jagged [2][$];
  byte last;
  initial begin
    jagged[1] = '{8'h77};
    {>>{jagged, last}} = 32'h11223344;
    $write("first %0d:", jagged[0].size());
    for (int i = 0; i < jagged[0].size(); i++) $write(" %h", jagged[0][i]);
    $write("\n");
    $display("second %0d", jagged[1].size());
    $display("last %h", last);
  end
endmodule
