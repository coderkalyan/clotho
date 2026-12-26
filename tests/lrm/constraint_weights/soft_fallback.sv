// If a hard constraint contradicts the soft constraint of the highest priority, the one below it
// applies (18.5.13.1, step 3 of the model).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x < 4; soft x == 2; soft x == 9; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d", ret, c.x);
  end
endmodule
