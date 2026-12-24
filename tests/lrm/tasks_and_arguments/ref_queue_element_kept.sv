module top;
  int q[$];
  task automatic hold(ref int r);
    q.push_front(1);
    r = r + 10;
  endtask
  initial begin
    q.push_back(2);
    q.push_back(6);
    hold(q[0]);
    $display("%0d %0d %0d", q[0], q[1], q[2]);
  end
endmodule
