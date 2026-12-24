// 6.8 (Table 6-7), 15.5.1, 15.5.5: an event that is a member or an element of
// an aggregate is an event of its own, and a queue element refers to the event
// put in. Each line shows whether the waiter woke when only its neighbours
// were triggered, and then when its own event was.
module t;
   typedef struct {
      event e;
      int x;
   } s_t;
   class C;
      s_t s;
   endclass
   s_t s1, s2;
   event m[2][3];
   event d[];
   event q[$];
   event a, b;
   C c1 = new;
   C c2 = new;
   bit w[5], early[5];
   initial begin
      d = new[2];
      q.push_back(a);
      q.push_back(b);
      fork
         @(s1.e) w[0] = 1;
         @(m[1][2]) w[1] = 1;
         @(d[1]) w[2] = 1;
         @(q[0]) w[3] = 1;
         @(c1.s.e) w[4] = 1;
      join_none
      #1 s1.x = 7;
      -> s2.e;
      -> m[0][2];
      -> m[1][1];
      -> d[0];
      -> b;
      -> c2.s.e;
      #1 early = w;
      -> s1.e;
      -> m[1][2];
      -> d[1];
      -> a;
      -> c1.s.e;
      #1 $display("structure: %b %b", early[0], w[0]);
      $display("two-dimensional array: %b %b", early[1], w[1]);
      $display("dynamic array: %b %b", early[2], w[2]);
      $display("queue: %b %b", early[3], w[3]);
      $display("structure in a class: %b %b", early[4], w[4]);
   end
endmodule
