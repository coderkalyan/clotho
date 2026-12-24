// 16.12.17: properties may be mutually recursive and pass each other their
// formals: a and b are required at alternate ticks.
module top;
  bit clk;
  logic go, a, b;
  int t;
  bit [0:7] fail;

  bit [0:7] gos = 8'b01000000;
  bit [0:7] as  = 8'b01010100;
  bit [0:7] bs  = 8'b00101000;

  property phase_1(p, q);
    p and (1'b1 |=> phase_2(p, q));
  endproperty

  property phase_2(r, s);
    s and (1'b1 |=> phase_1(r, s));
  endproperty

  a1: assert property (@(posedge clk) go |-> phase_1(a, b)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 8; t++) begin
      go = gos[t];
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
