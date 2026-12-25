// 7.10, 15.5.5: an event in a queue refers to the same synchronization object as the
// event that was pushed.
module top;
  event ev;
  event q[$];
  event got;

  initial begin
    @ev;
    $display("woke at %0d", $time);
  end

  initial begin
    q.push_back(ev);
    #1 got = q.pop_front();
    #1 ->got;
  end
endmodule
