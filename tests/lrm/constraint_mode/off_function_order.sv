// While on, block order makes y solved before x (18.5.11). y could then be 0,
// which contradicts x == 1 and y == x. While it is off there is no such order,
// and every call finds the only solution, x = y = 1.
class A;
  rand bit x, y;
  constraint one { x == 1; }
  constraint same { y == x; }
  constraint order { x >= value(y); }

  function bit value(bit v);
    return v;
  endfunction
endclass

module top;
  A a;
  int good;
  initial begin
    a = new;
    a.order.constraint_mode(0);
    good = 0;
    repeat (64)
      if (a.randomize() == 1 && a.x == 1 && a.y == 1) good++;
    $display("good=%0d", good);
    $finish;
  end
endmodule
