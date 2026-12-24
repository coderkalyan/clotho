// 16.12.17, Restriction 4 is about recursive instances only: another property
// may be given an expression of the formals.
module top;
  bit clk;
  logic go;
  logic [3:0] v;
  int t;
  bit [0:3] fail;

  bit [0:3] gos = 4'b1000;
  bit [0:3][3:0] vs = 16'h3672;

  property below_8(y);
    y < 8;
  endproperty

  property next_below_8(x);
    below_8(x + 1) and (1'b1 |=> next_below_8(x));
  endproperty

  a1: assert property (@(posedge clk) go |-> next_below_8(v))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      go = gos[t];
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
