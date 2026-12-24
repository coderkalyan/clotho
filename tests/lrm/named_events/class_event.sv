// 15.5.1, 15.5.3, 8.11: an event property is a separate event in each object.
// Methods wait on an inherited event by its bare name, through this, by its
// state before and after the trigger, as an element of an array and through
// another handle, while another method forked beside them triggers it.
module t;
   class Base;
      event e, f, arr[2];
      task fire();
         -> e;
      endtask
   endclass
   class C extends Base;
      int at[8];
      task w_bare(int i);
         @e at[i] = $time;
      endtask
      task w_parentheses();
         @(e) at[2] = $time;
      endtask
      task w_this();
         @(this.e) at[3] = $time;
      endtask
      task w_state();
         wait (e.triggered) at[4] = $time;
      endtask
      task w_element(int i);
         @(arr[i]) at[6] = $time;
      endtask
      task w_other(C o);
         @(o.e) at[7] = $time;
      endtask
      virtual task start(C o);
         fork
            w_bare(0);
            w_bare(1);
            w_parentheses();
            w_this();
            w_state();
            w_element(1);
            w_other(o);
            begin
               #3 fire();
               wait (e.triggered) at[5] = $time;
            end
         join_none
      endtask
   endclass
   C c = new;
   C d = new;
   initial begin
      c.start(d);
      #1 -> c.f;
      #1 -> c.arr[0];
      #2 ->> c.arr[1];
      #1 -> d.e;
      #1 $display("bare: %0d %0d", c.at[0], c.at[1]);
      $display("parentheses: %0d", c.at[2]);
      $display("this: %0d", c.at[3]);
      $display("state: %0d", c.at[4]);
      $display("state after the trigger: %0d", c.at[5]);
      $display("element: %0d", c.at[6]);
      $display("other object: %0d", c.at[7]);
   end
endmodule
