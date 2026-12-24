// 23.3.3.2, 15.5.5.1: an input port of type event is continuously assigned the
// event connected to it, so the instance waits on that event. The port needs
// var, as it would be a net without it (23.2.2.3). The waits start after time
// 0, when the assignment has been made.
module sub(input var event go, input var int id);
   initial begin
      #1;
      forever @go $display("u%0d at %0d", id, $time);
   end
endmodule

module t;
   event g0, g1;
   sub u0(g0, 0);
   sub u1(g1, 1);
   initial begin
      #2 -> g0;
      #2 -> g1;
      #2 -> g0;
   end
endmodule
