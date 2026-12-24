// 15.5.3: triggered called in a function gives the state at the time of the
// call, for an event of the module and for an argument. Each line shows the
// state before and after the trigger.
module t;
   event e;
   bit m0, a0;
   function bit of_module();
      return e.triggered;
   endfunction
   function bit of_argument(event ev);
      return ev.triggered;
   endfunction
   initial begin
      #1 m0 = of_module();
      a0 = of_argument(e);
      -> e;
      $display("module event: %b %b", m0, of_module());
      $display("argument: %b %b", a0, of_argument(e));
   end
endmodule
