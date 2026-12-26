// An inline constraint can call a function of the caller, here for the bounds of a range. The
// argument y of the object is solved first (18.5.11, 18.7).
module t;
  class C;
    rand bit [3:0] x;
    rand bit [1:0] y;
  endclass

  function automatic bit [3:0] triple(bit [3:0] v);
    return 3 * v;
  endfunction

  C c;
  int ret, failures;
  bit wrong;
  bit [15:0] seen;

  // A value of x has probability 1/8 and is missing after 1000 calls with probability below
  // 1e-56.
  initial begin
    c = new;
    repeat (1000) begin
      ret = c.randomize() with { x inside {[triple(y) : triple(y) + 1]}; };
      if (ret != 1) failures++;
      if (c.x != 3 * c.y && c.x != 3 * c.y + 1) wrong = 1;
      seen[c.x] = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("x seen: %b", seen);
  end
endmodule
