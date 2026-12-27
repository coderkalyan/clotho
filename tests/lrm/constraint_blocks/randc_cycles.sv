// A randc variable cycles through all its values (18.4.2). With the constraint x == lim and
// lim 5, each call solves x to 5 and returns 1; c takes each of its four values in four calls.
// With lim 99 no 4-bit x equals 99, so the call returns 0 (18.6.1).
module t;
  class C;
    randc bit [1:0] c;
    rand bit [3:0] x;
    int lim;
    constraint k { x == lim; }
  endclass

  initial begin
    C o = new;
    bit [3:0] seen;
    int r;
    int ok = 1;
    o.lim = 5;
    for (int i = 0; i < 4; i++) begin
      r = o.randomize();
      if (r != 1) ok = 0;
      seen[o.c] = 1;
    end
    $display("%0d %b", ok, seen);
    o.lim = 99;
    r = o.randomize();
    $display("%0d", r);
  end
endmodule
