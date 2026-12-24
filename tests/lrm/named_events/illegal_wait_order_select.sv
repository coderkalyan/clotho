// 15.5.4: an operand of wait_order is a hierarchical_identifier, which does not
// end in a select (Syntax 23-7).
module t;
   event a, b, ev[2];
   task w;
      wait_order (a, ev[0]) $display("ok at %0d", $time); else $display("fail at %0d", $time);
   endtask
   initial w();
   initial begin
      #1 -> a;
      #1 -> b;
   end
endmodule
