// Soft constraints under a random condition of their own iteration can all hold together, so they
// give the solutions of hard ones: g[0] and g[1] are never both 1 (18.5.13.1, last property).
module t;
  class C;
    rand bit g[2];
    rand bit [1:0] x;
    constraint c { foreach (g[i]) g[i] -> soft x == i + 1; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen_00, seen_10, seen_01, seen_11;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // Six solutions, so 500 calls miss one of them with probability below 1e-38.
  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g[0] && c.g[1]) seen_11[c.x] = 1;
      else if (c.g[0]) seen_10[c.x] = 1;
      else if (c.g[1]) seen_01[c.x] = 1;
      else seen_00[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("no condition true", seen_00 == 4'b1111);
    verdict("first condition true", seen_10 == 4'b0010);
    verdict("second condition true", seen_01 == 4'b0100);
    verdict("both conditions true", seen_11 == 4'b0000);
  end
endmodule
