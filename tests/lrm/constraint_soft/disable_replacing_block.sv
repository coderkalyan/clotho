// A disable soft in a block that replaces an inherited one belongs to the derived class. It discards
// the soft constraint of a base class block declared after the replaced one (18.5.13.1, 18.5.2,
// 18.5.13.2).
module t;
  class B;
    rand bit [1:0] x;
    constraint first { soft x != 3; }
    constraint second { soft x == 1; }
  endclass

  class D extends B;
    constraint first { disable soft x; }
  endclass

  D d;
  bit failed;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    repeat (500) begin
      if (d.randomize() != 1) failed = 1;
      seen[d.x] = 1;
    end
    verdict("calls", !failed);
    verdict("values", seen == 4'b1111);
  end
endmodule
