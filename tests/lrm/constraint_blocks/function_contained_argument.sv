// An argument can be a random variable of a contained object. It is solved before x, with the
// constraints of its own object (18.5.8, 18.5.11).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v inside {1, 5}; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    function bit [3:0] twice(bit [3:0] v);
      return 2 * v;
    endfunction
    constraint c { x == twice(inner.v); }
  endclass

  Outer o;
  int failures;
  bit wrong;
  bit [15:0] seen;

  // One of the two values of v is missing after 1000 calls with probability below 1e-299.
  initial begin
    o = new;
    o.inner = new;
    repeat (1000) begin
      if (o.randomize() != 1) failures++;
      if (o.x != 2 * o.inner.v) wrong = 1;
      seen[o.inner.v] = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("v is 1 or 5: %b", seen == 16'b0000_0000_0010_0010);
  end
endmodule
