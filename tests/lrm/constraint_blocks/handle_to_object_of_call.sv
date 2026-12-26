// A handle that leads to another object of the call names random variables of that object,
// which are solved together with those that the constraint restricts (18.5.8).
module t;
  typedef class C;

  class D;
    rand bit [3:0] y;
    C back;
    constraint k { y == back.x; }
  endclass

  class C;
    rand bit [3:0] x;
    rand D d;
  endclass

  C c;
  bit failed;

  initial begin
    c = new;
    c.d = new;
    c.d.back = c;
    repeat (100) begin
      if (c.randomize() != 1 || c.d.y != c.x) failed = 1;
    end
    $display("failed: %0d", failed);
  end
endmodule
