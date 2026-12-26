// In F(G(y)) the variable y is solved first, then G and F are called, then x is solved
// (18.5.11).
module t;
  class C;
    rand bit [3:0] x, y;
    function bit [3:0] twice(bit [3:0] v);
      return 2 * v;
    endfunction
    function bit [3:0] plus_one(bit [3:0] v);
      return v + 1;
    endfunction
    constraint c {
      y inside {1, 2};
      x == plus_one(twice(y));
    }
  endclass

  C c;
  int failures;
  bit wrong;
  bit [15:0] seen;

  // One of the two values of y is missing after 1000 calls with probability below 1e-299.
  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failures++;
      if (c.x != 2 * c.y + 1) wrong = 1;
      seen[c.x] = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("x is 3 or 5: %b", seen == 16'b0000_0000_0010_1000);
  end
endmodule
