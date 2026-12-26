// A soft constraint on the later variable has no influence on the argument. It is dropped if the
// chosen y contradicts it (18.5.11, 18.5.13; ruling 5 of completion-details).
module t;
  class C;
    rand bit [3:0] x, y;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {2, 4, 8};
      soft x == 5;
      x <= same(y);
    }
  endclass

  C c;
  int failures, eights;
  bit wrong;

  // y is 8 in 1333 calls. By the Hoeffding bound the probability of a count outside 1133 to 1533
  // is below 5e-9.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failures++;
      if ((c.y == 8) != (c.x == 5) || c.x > c.y) wrong = 1;
      eights += (c.y == 8);
    end
    $display("failures: %0d", failures);
    $display("x is 5 if y is 8: %s", wrong ? "wrong" : "ok");
    $display("uniform argument: %s", eights >= 1133 && eights <= 1533 ? "ok" : "wrong");
  end
endmodule
