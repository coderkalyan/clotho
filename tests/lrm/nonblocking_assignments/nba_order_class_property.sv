// 4.6 b), 10.4.2, 9.4.5, 9.4.2: updates of a class property and of a variable have one
// order.
module top;
  class C;
    logic p = 0;
  endclass

  C o = new;
  logic a = 0;
  int x = 0, y = 0;

  initial begin
    x <= @(posedge o.p) 1;
    x <= @(posedge a) 2;
    #1 o.p <= 1;
    a <= 1;
    #1 $display("property, variable %0d", x);

    o.p = 0;
    a = 0;
    y <= @(posedge a) 1;
    y <= @(posedge o.p) 2;
    #1 a <= 1;
    o.p <= 1;
    #1 $display("variable, property %0d", y);
  end
endmodule
