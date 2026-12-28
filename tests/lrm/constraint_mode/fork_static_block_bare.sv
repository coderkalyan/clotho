// A fork child turns off the static block `s` by its bare name, in a method of A, called on a D
// object. For that object the name is D's block (LRM 18.5.2, as for a virtual method), so A's
// block stays on and D's is off. The same call without a fork gives the same result.
class A;
  rand bit [7:0] x;
  static constraint s { x == 1; }
  task t;
    fork
      s.constraint_mode(0);
    join
  endtask
endclass
class D extends A;
  static constraint s { x == 2; }
endclass

module top;
  D d;
  A a;
  initial begin
    d = new;
    a = new;
    d.t();
    $display("%0d %0d", a.s.constraint_mode(), d.s.constraint_mode());
    $finish;
  end
endmodule
