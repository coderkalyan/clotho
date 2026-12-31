// A disable soft under a random condition also reaches only soft constraints of lower priority. The
// one after it holds whether or not the condition is true (18.5.13.2, 18.5.13.1; ruling: question 1
// of disable-soft).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { if (g) disable soft x; soft x == 1; }
  endclass

  C c;
  bit failed, wrong_x;
  bit [1:0] seen_g;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 1) wrong_x = 1;
      seen_g[c.g] = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong_x);
    verdict("condition", seen_g == 2'b11);
  end
endmodule
