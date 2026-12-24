// 9.4 syntax: @* and @(*) are the same control, and white space between their
// tokens does not matter, although (* and *) are also the attribute delimiters.
module top;
  int a = 0, w = 0, x = 0, y = 0, z = 0;

  always @* w = a;
  always @*x = a;
  always @(*) y = a;
  always @ ( * ) z = a;

  initial begin
    #1 a = 5;
    #1 $display("%0d %0d %0d %0d", w, x, y, z);
  end
endmodule
