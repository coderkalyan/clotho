// 20.9, 6.24.3: queues and dynamic arrays are bit-stream types; the elements
// present at the time of the call are counted.
module top;
  bit [7:0] q [$];
  byte d [];
  initial begin
    $display("empty queue %0d %b", $countones(q), $onehot0(q));
    q.push_back(8'd3);
    q.push_back(8'd5);
    $display("queue %0d", $countones(q));
    d = new[3];
    d[0] = -1;
    d[1] = -1;
    d[2] = 1;
    $display("dynamic array %0d", $countones(d));
  end
endmodule
