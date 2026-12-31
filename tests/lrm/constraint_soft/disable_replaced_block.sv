// A block of a derived class replaces the one of the same name in the base class, together with its
// disable soft, which then discards nothing (18.5.2, 18.5.13.2).
module t;
  class B;
    rand bit [1:0] x;
    constraint value { soft x == 1; }
    constraint free { disable soft x; }
  endclass

  class D extends B;
    constraint free { }
  endclass

  D d;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    repeat (50) begin
      if (d.randomize() != 1) failed = 1;
      if (d.x != 1) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
