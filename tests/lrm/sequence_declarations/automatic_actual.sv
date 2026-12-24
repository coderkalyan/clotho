// 16.6, 16.8: a procedural assertion may pass an automatic variable to a named sequence.
module top;
  bit clk;
  logic a;
  int d;
  int n;
  bit [2:0] hit;

  sequence s(k);
    a ##1 d == k;
  endsequence

  always @(posedge clk)
    for (int i = 0; i < 3; i++)
      cover property (s(i)) hit[i] = 1;

  initial begin
    for (n = 1; n <= 4; n++) begin
      a = (n == 1 || n == 3);
      case (n)
        2: d = 2;
        4: d = 0;
        default: d = 7;
      endcase
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("matched for i in %b", hit);
  end
endmodule
