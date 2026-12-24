// 23.3.3.2, 15.5.5.1: an event connected to an output port of type event is
// continuously assigned the event of the instance, so a trigger in the instance
// reaches a process waiting outside. The waits start after time 0, when the
// assignment has been made.
module sub(output event done, input var int d);
   initial begin
      #1;
      #(d) -> done;
   end
endmodule

module t;
   event d0, d1;
   sub u0(d0, 4);
   sub u1(d1, 2);
   initial begin
      #1;
      @d0 $display("d0 at %0d", $time);
   end
   initial begin
      #1;
      @d1 $display("d1 at %0d", $time);
   end
endmodule
