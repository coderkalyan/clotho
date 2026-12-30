// Each execution of a call uses the current values of the caller's variables, in the
// constraints and in their conditions (18.5.8, 18.7).
module t;
  class C;
    rand bit [15:0] x, y;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    for (int i = 1; i <= 3; i++) begin
      ret = c.randomize() with {
        x == 100 * i;
        if (i == 2) y == 7;
        else y == 8;
      };
      $display("returned %0d: %0d %0d", ret, c.x, c.y);
    end
  end
endmodule
