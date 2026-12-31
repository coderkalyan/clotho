// disable soft in one branch of a random condition, a soft constraint in the other. Only with g at 1
// do both soft constraints hold, so g is always 1 and x is free (18.5.13.2, 18.5.6; ruling: question
// 1 of soft-details).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c {
      soft x == 1;
      if (g) disable soft x;
      else soft x == 2;
    }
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
