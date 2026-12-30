// constraint_mode() with no name applies to every block of the object (LRM 18.9). A class with
// no block has nothing to change, so the call is legal and randomize() is unaffected.
class A;
  rand bit [3:0] x;
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d", ok);
    $finish;
  end
endmodule
