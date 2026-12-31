// If x is inactive and its value is not in the set, a random condition of the dist is false. The
// call does not fail (18.5.3, 18.5.5, 18.8).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { g -> x dist {1 := 1, 2 := 1}; }
  endclass

  C c;

  function automatic void check(C h, bit [1:0] x);
    bit seen[2];
    bit failed;
    h.x = x;
    repeat (200)
      if (h.randomize() == 1) seen[h.g] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x=%0d: g is", h.x);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    c = new;
    c.x.rand_mode(0);
    check(c, 1);
    check(c, 3);
  end
endmodule
