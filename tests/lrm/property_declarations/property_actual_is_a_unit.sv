// F.4.1.1: an actual replaces the formal as a parenthesized whole: this checks
// (a or b) and c, though "and" binds tighter than "or".
module top;
  bit clk;
  logic a, b, c;
  int t;
  bit [0:3] fail;

  bit [0:3] as = 4'b1100;
  bit [0:3] bs = 4'b0110;
  bit [0:3] cs = 4'b0111;

  property both(property x, property y);
    x and y;
  endproperty

  a1: assert property (@(posedge clk) both(a or b, c)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      a = as[t];
      b = bs[t];
      c = cs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
