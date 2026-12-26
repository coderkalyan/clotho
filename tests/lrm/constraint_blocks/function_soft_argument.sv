// Soft priorities count only among constraints that are solved together. The soft constraint on
// the argument holds, although the one on x has the higher soft priority and is dropped for it
// (18.5.11, 18.5.13.1; ruling 5 of completion-details).
module t;
  class C;
    rand bit [3:0] x, y;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {2, 4, 8};
      x <= same(y);
      soft y == 2;
      soft x == 5;
    }
  endclass

  C c;
  int failures;
  bit wrong;

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failures++;
      if (c.y != 2 || c.x > 2) wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("y is 2: %s", wrong ? "wrong" : "ok");
  end
endmodule
