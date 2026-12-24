module top;
  int q[$];
  task automatic hold(ref int r);
    q = {q, 6};
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    q.push_back(2);
    hold(q[0]);
    $display("queue %0d %0d", q[0], q[1]);
  end
endmodule
