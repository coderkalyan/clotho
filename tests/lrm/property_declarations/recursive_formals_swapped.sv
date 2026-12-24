// 16.12.17, F.4.1.1: each level binds the formals anew, all at once: x is a at
// even ticks and b at odd ones.
module top;
  bit clk;
  logic go, a, b;
  int t;
  bit [0:4] fail;

  bit [0:4] gos = 5'b10000;
  bit [0:4] as  = 5'b10100;
  bit [0:4] bs  = 5'b01010;

  property alternate(x, y);
    x and (1'b1 |=> alternate(y, x));
  endproperty

  a1: assert property (@(posedge clk) go |-> alternate(a, b))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 5; t++) begin
      go = gos[t];
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
