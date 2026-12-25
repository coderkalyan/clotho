// 7.10.3, 13.5.2: a suspended task keeps its reference while another process changes
// the queue, and its write is seen at once, before the task returns.
module top;
  int q[$] = {10, 20, 30};

  task automatic hold(ref int r);
    #2 r = 99;
    #2 $display("returning");
  endtask

  initial hold(q[1]);

  initial begin
    #1 q.push_front(5);
    #2 $display("%0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
