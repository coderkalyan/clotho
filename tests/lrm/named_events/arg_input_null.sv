// 6.17, 13.5: null can be passed for an event argument.
module t;
   event e;
   task show(event ev);
      $display("null: %b", ev == null);
   endtask
   initial begin
      show(null);
      show(e);
   end
endmodule
