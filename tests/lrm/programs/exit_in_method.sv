// 24.7, 8.20, 8.26: $exit in a method reached through a base class handle or an
// interface class handle terminates the program of the calling thread.
class Base;
  virtual task quit();
  endtask
endclass

class Derived extends Base;
  virtual task quit();
    $exit();
  endtask
endclass

interface class Quitter;
  pure virtual task quit();
endclass

class Impl implements Quitter;
  virtual task quit();
    $exit();
  endtask
endclass

module top;
endmodule

program p1;
  Derived d;
  Base b;
  initial begin
    d = new;
    b = d;
    b.quit();
    $display("continued after base class handle");
  end
endprogram

program p2;
  Impl i;
  Quitter q;
  initial begin
    i = new;
    q = i;
    q.quit();
    $display("continued after interface class handle");
  end
endprogram

program p3;
  initial #20 $display("p3 done");
endprogram
