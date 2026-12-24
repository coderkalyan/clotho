// 16.12: a property may be declared in a generate block. Each instance of the
// block has its own, with its own genvar value.
module top;
  bit clk;
  logic [3:0] v;
  int t;
  bit [0:3] fail [2];

  bit [0:3][3:0] vs = 16'h3572;

  for (genvar g = 0; g < 2; g++) begin : lane
    property below(x);
      x < 4 + 2 * g;
    endproperty
    a1: assert property (@(posedge clk) below(v)) else fail[g][t] = 1;
  end

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("lane 0: fail %b", fail[0]);
    $display("lane 1: fail %b", fail[1]);
  end
endmodule
