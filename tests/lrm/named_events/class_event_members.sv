// 15.5.1, 15.5.3, 15.5.5: ->> from outside an object reaches the methods waiting
// on the event property, on a queue property that holds the same event and on
// an event in a structure property. A method can trigger its event argument.
module t;
   typedef struct {
      event e;
      int x;
   } s_t;
   class C;
      event g;
      event q[$];
      s_t s;
      int at[4];
      function new();
         q.push_back(g);
      endfunction
      task w_bare();
         @g at[0] = $time;
      endtask
      task w_queue();
         @(q[0]) at[1] = $time;
      endtask
      task w_struct();
         @(s.e) at[2] = $time;
      endtask
      task w_struct_state();
         wait (s.e.triggered) at[3] = $time;
      endtask
      task trigger(event ev);
         -> ev;
      endtask
   endclass
   C c = new;
   event h;
   int th;
   initial @h th = $time;
   initial fork
      c.w_bare();
      c.w_queue();
      c.w_struct();
      c.w_struct_state();
   join
   initial begin
      #1 ->> c.g;
      #1 ->> c.s.e;
      #1 c.trigger(h);
      #1 $display("property: %0d", c.at[0]);
      $display("queue: %0d", c.at[1]);
      $display("structure: %0d", c.at[2]);
      $display("structure state: %0d", c.at[3]);
      $display("argument: %0d", th);
   end
endmodule
