// 15.5.5, 13.5.1: a task can wait on its event argument, and concurrent calls
// of an automatic task wait each on their own.
module t;
   event a, b;
   task automatic await_event(event ev, int id);
      @ev $display("call %0d at %0d", id, $time);
   endtask
   initial fork
      await_event(a, 1);
      await_event(b, 2);
   join
   initial begin
      #1 -> b;
      #1 -> a;
   end
endmodule
