// 8.11: this reaches the property, parameter, local parameter or method of the
// object when an argument or a variable hides its name.
class Demo;
  parameter int P = 7;
  localparam int L = 8;
  int x;
  function new(int x);
    x = x + 1;
    this.x = x;
    x = 50;
  endfunction
  function int get();
    return 9;
  endfunction
  function void show(int x, int P, int L);
    int get;
    get = 4;
    $display("inner %0d %0d %0d %0d", x, P, L, get);
    $display("this %0d %0d %0d %0d", this.x, this.P, this.L, this.get());
  endfunction
endclass

module top;
  Demo d;
  initial begin
    d = new(10);
    d.show(1, 2, 3);
  end
endmodule
