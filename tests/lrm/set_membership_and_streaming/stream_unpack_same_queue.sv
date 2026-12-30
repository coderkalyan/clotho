// 11.4.14.4: a queue is resized to fit its range and keeps the elements outside it. Here the same queue is two
// operands, and the second range reads an element that the first one unpacks.
module stream_unpack_same_queue;
  bit [7:0] q[$];

  initial begin
    {>>{q with [0], q with [1 +: q[0]]}} = 24'h02_A1_A2;
    $display("grows: size=%0d %h %h %h", q.size(), q[0], q[1], q[2]);

    q = '{8'h10, 8'h01, 8'h12, 8'h13, 8'h14};
    {>>{q with [1], q with [2 +: q[1]]}} = 24'h02_B1_B2;
    $display("keeps the rest: size=%0d %h %h %h %h %h",
             q.size(), q[0], q[1], q[2], q[3], q[4]);
  end
endmodule
