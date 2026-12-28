// In a constraint that refers to an element, the size of that array is state. Such
// a constraint does not constrain the size, so the array keeps it and a[0] adapts.
module top;
  class C;
    rand int a[];
    constraint c { a[0] == a.size(); }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.a = '{9, 9, 9};
    ok = c.randomize();
    $display("ok=%0d size=%0d a[0]=%0d", ok, c.a.size(), c.a[0]);
    c.a = '{9, 9};
    ok = c.randomize();
    $display("ok=%0d size=%0d a[0]=%0d", ok, c.a.size(), c.a[0]);
  end
endmodule
