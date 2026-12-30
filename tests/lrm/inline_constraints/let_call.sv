// The body of a let can be a call with an inline block. The block uses the arguments of the
// let. Its other names are looked up where the let is declared, not where it is used
// (11.12, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  int lim = 100;

  let fill(obj, n) = obj.randomize() with { x == n + lim; };

  function automatic int run(C c, int lim);
    return fill(c, lim + 1);
  endfunction

  C c;
  int ret;

  initial begin
    c = new;
    ret = run(c, 6);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
