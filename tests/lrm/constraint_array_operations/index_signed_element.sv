// The element that a random index selects keeps its type (11.8.1): s[y] is signed, so -1 is below 0
// and is extended with its sign to the width of n (11.8.2). The only solution is y == 0 with
// n == -1.
module t;
  class C;
    rand bit [1:0] y;
    rand int n;
    byte s[3] = '{-1, 5, 3};
    constraint c { s[y] < 0; n == s[y]; }
  endclass

  C c;
  bit failed, wrong;

  initial begin
    c = new;
    repeat (50) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y != 0 || c.n != -1) wrong = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
  end
endmodule
