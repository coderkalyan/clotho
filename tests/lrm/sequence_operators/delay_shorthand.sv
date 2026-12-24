// ##[*] is ##[0:$] and ##[+] is ##[1:$]: only the first accepts b at tick 0,
// where a is true.
module top;
  bit clk, a, b;
  int tick;
  string star, plus;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b10010;

  cover sequence (@(posedge clk) a ##[*] b) star = {star, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##[+] b) plus = {plus, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("star:%s", star);
    $display("plus:%s", plus);
    $finish;
  end
endmodule
