// A `with` clause that reads an element of an array whose size the call chooses is solved
// after that size (18.5.7.1, 18.5.7.2).
module t;
  class C;
    rand bit [3:0] b[];
    rand bit [3:0] a[2];
    rand int x;
    constraint c {
      b.size() == 2;
      x == a.sum() with (int'(item) + int'(b[1]));
    }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    repeat (50) begin
      c.b.delete();
      if (c.randomize() != 1) failed = 1;
      else if (c.x != int'(c.a[0]) + int'(c.a[1]) + 2 * int'(c.b[1])) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
