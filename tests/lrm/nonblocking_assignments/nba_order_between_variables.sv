// 4.6 b), 9.4.2: updates of different variables are performed in execution order
// too, so each expression below is 1 after every update and never changes.
module top;
  logic a = 1'b1;
  logic b = 1'b0;
  logic c = 1'b0;
  logic d = 1'b1;
  int ab = 0;
  int cd = 0;

  always @(a | b) ab = ab + 1;
  always @(c | d) cd = cd + 1;

  initial begin
    #1;
    b <= 1'b1;
    a <= 1'b0;
    c <= 1'b1;
    d <= 1'b0;
    #1;
    $display("later declared first %0d", ab);
    $display("earlier declared first %0d", cd);
  end
endmodule
