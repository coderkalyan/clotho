// b[*] is b[*0:$] and b[+] is b[*1:$]: only the first accepts c right after a, at
// tick 1. Neither accepts c at tick 5, because b is false at tick 3.
module top;
  bit clk, a, b, c;
  int tick;
  string star, plus;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b011000;
  localparam bit [0:5] C = 6'b010101;

  cover sequence (@(posedge clk) a ##1 b[*] ##1 c) star = {star, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[+] ##1 c) plus = {plus, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("star:%s", star);
    $display("plus:%s", plus);
    $finish;
  end
endmodule
