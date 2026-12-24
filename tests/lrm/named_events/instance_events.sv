// 15.5.1, 15.5.3, 23.6: each instance of a module has its own events, triggered
// and waited for from inside and from outside. The number is a port, so both
// instances have the same parameters.
module leaf(input var int id);
   event e, f;
   always @e $display("%0d: e at %0d", id, $time);
   initial @f $display("%0d: f at %0d, state %b", id, $time, f.triggered);
   initial begin
      #10;
      #(id) -> e;
      ->> f;
   end
endmodule

module t;
   leaf u1(1);
   leaf u2(2);
   initial @u1.f #5 $display("parent at %0d", $time);
   initial begin
      #1 -> u2.e;
      #1 -> u1.e;
   end
endmodule
