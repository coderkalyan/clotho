// 26.2, 26.3: package items are reached with p::name; a package body resolves names in the package.
package p;
  parameter int WIDTH = 6;
  typedef enum { RED = 3, GREEN = 7 } color_t;
  int count = 40;
  function int scaled(int n);
    return n * WIDTH + count;
  endfunction
  task bump(input int by);
    count += by;
  endtask
endpackage : p

module top;
  int count = 1;
  int WIDTH = 2;
  p::color_t color;
  initial begin
    color = p::GREEN;
    p::bump(5);
    $display("parameter %0d", p::WIDTH);
    $display("variable %0d", p::count);
    $display("enum %0d %s", color, color.name());
    $display("function %0d", p::scaled(2));
    p::count = 9;
    $display("written %0d, local %0d", p::count, count);
  end
endmodule
