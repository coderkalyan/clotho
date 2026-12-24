// The delay of a nonblocking assignment may be automatic: it is read at once.
// Ruling on 13.3.2, which bars automatic variables only from the event controls.
module t;
  int q = 1;
  task automatic sched(int d);
    q <= #d 2;
  endtask
  initial begin
    sched(3);
    #2 $display("t=2 q=%0d", q);
    #2 $display("t=4 q=%0d", q);
  end
endmodule
