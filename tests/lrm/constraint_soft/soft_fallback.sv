// If a hard constraint contradicts the soft constraint of the highest priority, the one below it
// applies (18.5.13.1, step 3 of the model).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x < 4; soft x == 2; soft x == 9; }
  endclass

  C c;
  int ret;
  bit other;

  initial begin
    c = new;
    repeat (20) begin
      ret = c.randomize();
      if (ret != 1 || c.x != 2) other = 1;
    end
    $display("returned %0d x=%0d, other results: %0d", ret, c.x, other);
  end
endmodule
