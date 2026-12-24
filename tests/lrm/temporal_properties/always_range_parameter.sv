// 16.12.11: the bounds of the range are any constant expressions, here ones that
// differ between two instances of a module.
module unit #(parameter int LO = 0) (input bit clk, input bit start, input bit a);
  int pass, fail;

  property p;
    always [LO:LO + 1] a;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;
endmodule

module top;
  bit clk, start, a;
  bit [0:7] a_trace = 8'b0110_0000;

  unit #(.LO(1)) from_1 (.clk(clk), .start(start), .a(a));
  unit #(.LO(3)) from_3 (.clk(clk), .start(start), .a(a));

  initial begin
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("range 1 to 2: pass=%0d fail=%0d", from_1.pass, from_1.fail);
    $display("range 3 to 4: pass=%0d fail=%0d", from_3.pass, from_3.fail);
    $finish;
  end
endmodule
