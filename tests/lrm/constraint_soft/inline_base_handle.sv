// An inline soft constraint is above all constraints of the object, also above those of a derived
// class when the call is made through a handle of the base class (18.5.13.1, 18.5.2, 18.7).
module t;
  class B;
    rand bit [2:0] x;
    constraint b { soft x == 1; }
  endclass

  class D extends B;
    constraint d { soft x == 2; }
  endclass

  B b;
  D d;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    b = d;
    repeat (20) begin
      if ((b.randomize() with { soft x == 3; }) != 1) failed = 1;
      if (b.x != 3) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
