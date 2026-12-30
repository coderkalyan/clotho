// The object has two arrays named a. Both are randomized, and each loop refers
// to the array that is visible in its own class.
module top;
  class Base;
    rand bit [1:0] a[3];
    constraint cb { foreach (a[i]) a[i] == i + 1; }
  endclass

  class Derived extends Base;
    rand bit [2:0] a[2];
    constraint cd { foreach (a[i]) a[i] == i + 5; }
  endclass

  Base b;
  Derived d;
  int ok;

  initial begin
    d = new;
    b = d;
    ok = d.randomize();
    $display("ok=%0d", ok);
    $display("Base::a=%0d %0d %0d", b.a[0], b.a[1], b.a[2]);
    $display("Derived::a=%0d %0d", d.a[0], d.a[1]);
  end
endmodule
