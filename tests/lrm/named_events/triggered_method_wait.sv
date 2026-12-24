// 9.4.2, 9.4.3, 15.5.3: a wait or an event control on a method that reads the
// triggered state of an event property is reevaluated when the event is
// triggered.
module t;
   class C;
      event e;
      function bit seen();
         return e.triggered;
      endfunction
   endclass
   C c = new;
   int t_blocking, t_nonblocking, t_control;
   initial begin
      wait (c.seen()) t_blocking = $time;
      #1 wait (c.seen()) t_nonblocking = $time;
   end
   initial @(c.seen()) t_control = $time;
   initial begin
      #2 -> c.e;
      #3 ->> c.e;
      #1 $display("wait, ->: %0d", t_blocking);
      $display("wait, ->>: %0d", t_nonblocking);
      $display("event control: %0d", t_control);
   end
endmodule
