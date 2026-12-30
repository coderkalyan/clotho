// A call in the condition of a loop is made again before each iteration, with the current
// values of the caller. It ends the loop when it returns 0 (12.7.4, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    constraint low { x < 30; }
  endclass

  C c;
  int n;

  initial begin
    c = new;
    n = 0;
    while (c.randomize() with { x == 10 * n + 5; }) begin
      $display("%0d", c.x);
      n++;
    end
    $display("end: n %0d, x %0d", n, c.x);
  end
endmodule
