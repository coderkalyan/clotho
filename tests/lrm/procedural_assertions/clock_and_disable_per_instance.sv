// 16.14.6, 16.14.6.4: each instance of a module has its own inferred clock and its own pending
// assertion instances, so a disable in one leaves those of the other.
module sub(input var bit clk, input var bit ck2, input var bit go, input var int id);
  bit ok = 1;
  always @(posedge clk)
    assert property (ok) $display("inferred clock of %0d at %0d", id, $time); else $display("fail");
  always @(go) begin : b
    a1: assert property (@(posedge ck2) ok) $display("a1 of %0d at %0d", id, $time);
    else $display("fail");
  end
endmodule

module t;
  bit clk0, clk1, ck2, go;
  sub u0(.clk(clk0), .ck2(ck2), .go(go), .id(0));
  sub u1(.clk(clk1), .ck2(ck2), .go(go), .id(1));
  initial begin
    #10 clk0 = 1;
    #10 clk1 = 1;
    #10 go = 1;
    #0 disable u0.b.a1;
    #10 ck2 = 1;
    #10 $finish;
  end
endmodule
