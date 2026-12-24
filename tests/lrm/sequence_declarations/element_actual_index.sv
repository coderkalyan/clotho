// 16.8.1, F.4.1: the index of an array element passed as an actual is sampled at each reference.
module top;
  bit clk;
  bit mem [2] = '{1, 0};
  int i;
  int n;
  bit [1:5] ti = 5'b01001;

  sequence stays(x);
    x ##1 x;
  endsequence

  // mem[i] is 1, 0, 1, 1, 0.
  cover property (@(posedge clk) stays(mem[i])) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 5; n++) begin
      i = ti[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
