// 16.12.2: only the whole sequence is barred from an empty match; an operand of
// it may admit one.
module top;
  bit clk;
  logic a, b;
  int t;
  bit [0:4][3:0] n_pass, n_fail;

  bit [0:4] as = 5'b01000;
  bit [0:4] bs = 5'b10100;

  a1: assert property (@(posedge clk) a[*0:1] ##1 b)
    n_pass[t]++; else n_fail[t]++;

  initial begin
    for (t = 0; t < 5; t++) begin
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("pass %h fail %h", n_pass, n_fail);
  end
endmodule
