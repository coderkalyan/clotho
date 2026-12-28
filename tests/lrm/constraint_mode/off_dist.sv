// An active dist allows only the values in its list, here 7 (18.5.3), which
// contradicts block d.
class A;
  rand int x;
  constraint w { x dist {7 := 1}; }
  constraint d { x == 3; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.w.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
