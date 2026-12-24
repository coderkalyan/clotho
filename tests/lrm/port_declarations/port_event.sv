// A port can be an event. The wait starts after time 0, once the port holds the
// event it is connected to.
module waiter(input var event e);
  initial begin
    #1;
    @(e);
    $display("event received");
  end
endmodule

module top;
  event ev;
  waiter u(.e(ev));
  initial begin
    #5;
    $display("triggering");
    -> ev;
  end
endmodule
