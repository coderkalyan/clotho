module top;
  int q[$];
  task automatic hold(ref int r);
    void'(q.pop_front());
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    q.push_back(2);
    q.push_back(6);
    hold(q[0]);
    $display("queue %0d size %0d", q[0], q.size());
  end
endmodule
