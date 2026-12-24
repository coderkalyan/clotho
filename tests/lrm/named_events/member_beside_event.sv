// 9.4.2, 9.4.3: a write to a member of a structure releases a wait on that
// member, also when another member of the structure is an event. The structure
// is a class property, waited on in a method and from outside the class.
module t;
   typedef struct {
      event e;
      int f;
   } s_t;
   class C;
      s_t s;
      int at;
      task w();
         wait (s.f == 1) at = $time;
      endtask
   endclass
   C c = new;
   int outside;
   initial c.w();
   initial wait (c.s.f == 1) outside = $time;
   initial begin
      #2 c.s.f = 1;
      #1 $display("method: %0d", c.at);
      $display("outside: %0d", outside);
   end
endmodule
