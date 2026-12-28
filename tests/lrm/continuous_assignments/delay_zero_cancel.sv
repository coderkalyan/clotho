// 10.3.3 b, c and 28.16: with a delay of zero too, a pending update is descheduled when the
// right-hand side returns to the value of the left-hand side before the update is made. So
// every target ends with the last value of its source.
module top;
  logic i, whole, sel [2], g;
  logic [1:0] part;
  real ri, r;
  int ui [2], u [2];
  wire #0 n;
  int zero = 0;
  logic by_variable;
  assign #0 whole = i;
  assign #0 sel[0] = i;
  assign #0 part[1] = i;
  assign #0 r = ri;
  assign #0 u = ui;
  assign #(zero) by_variable = i;
  assign n = i;
  buf #0 (g, i);

  initial begin
    i = 1; ri = 1; ui = '{1, 1};
    #10 i = 0; ri = 0; ui = '{0, 0};
    #0 i = 1; ri = 1; ui = '{1, 1};
    #5 $display("whole %b select %b %b real %0.0f array %p variable %b net %b gate %b",
                whole, sel[0], part[1], r, u, by_variable, n, g);
  end
endmodule
