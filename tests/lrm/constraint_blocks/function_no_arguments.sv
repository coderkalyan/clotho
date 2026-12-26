// A function without random arguments is called in every randomize(), after pre_randomize(). Its
// result is a state variable and creates no order: x and y are solved together (18.5.11, 18.6.2).
module t;
  class C;
    rand bit [3:0] x, y;
    bit [3:0] requested, n;
    function void pre_randomize();
      n = requested;
    endfunction
    function bit [3:0] limit();
      return n;
    endfunction
    constraint c {
      x < y;
      y == limit();
    }
  endclass

  C c;
  int failures;

  initial begin
    c = new;
    c.requested = 1;
    repeat (100) if (c.randomize() != 1) failures++;
    $display("failures: %0d, x=%0d y=%0d", failures, c.x, c.y);
    c.requested = 0;
    $display("limit 0 returned %0d", c.randomize());
    c.requested = 9;
    repeat (100) if (c.randomize() != 1) failures++;
    $display("failures: %0d, y=%0d", failures, c.y);
  end
endmodule
