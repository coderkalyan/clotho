// 8.12, 9.4.3: the same where a process waits on a property of the class. The waiter stays
// with the object it named, so it wakes for that object and not for the copy.
typedef class Derived;

class Base;
  int x;
  Derived d;
endclass

class Derived extends Base;
endclass

module top;
  Base a, c;

  initial begin
    a = new;
    a.x = 5;
    c = new a;
    fork
      begin
        wait (a.x == 6);
        $display("woke at %0t: %0d %0d", $time, a.x, c.x);
      end
    join_none
    #1 c.x = 6;
    #1 a.x = 6;
  end
endmodule
