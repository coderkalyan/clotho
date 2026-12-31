// Where the condition of a disable soft is false, a hard constraint contradicts the soft one. The
// soft constraint can still be kept by making the condition true, so g is always 1 (18.5.13,
// 18.5.13.2; ruling: question 1 of disable-soft).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
    constraint b { if (g) disable soft x; }
    constraint h { !g -> x != 1; }
  endclass

  C c;
  bit failed, wrong_g;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g != 1) wrong_g = 1;
      seen[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("condition", !wrong_g);
    verdict("values", seen == 4'b1111);
  end
endmodule
