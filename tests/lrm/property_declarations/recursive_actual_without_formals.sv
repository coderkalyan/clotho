// 16.12.17, Restriction 4: the actual of a recursive instance may be an
// expression without formals: x is a at the first tick and b ^ c after it.
module top;
  bit clk;
  logic go, a, b, c;
  int t;
  bit [0:4] fail;

  bit [0:4] gos = 5'b01000;
  bit [0:4] as  = 5'b01001;
  bit [0:4] bs  = 5'b00101;
  bit [0:4] cs  = 5'b00011;

  property first_then_rest(x);
    x and (1'b1 |=> first_then_rest(b ^ c));
  endproperty

  a1: assert property (@(posedge clk) go |-> first_then_rest(a))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 5; t++) begin
      go = gos[t];
      a = as[t];
      b = bs[t];
      c = cs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
