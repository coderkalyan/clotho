// 16.8, 16.8.1 by 16.12: a type applies to the formals after it, up to the next
// type; "untyped" ends it. Here y is a bit and z has the type of its actual.
module top;
  bit clk;
  logic [7:0] v;
  int t;
  bit [0:3] fail;

  bit [0:3][7:0] vs = 32'h02010004;

  property carried(bit x, y, untyped z);
    x && !y && z;
  endproperty

  a1: assert property (@(posedge clk) carried(1'b1, v, v)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
