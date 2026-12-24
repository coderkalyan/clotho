// 16.12.10: the index of nexttime is any constant expression, here one that
// differs between two instances of a module.
module unit #(parameter int N = 1) (input bit clk, input bit start, input bit a);
  int pass, fail;

  property p;
    nexttime [N - 1] a;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;
endmodule

module top;
  bit clk, start, a;
  bit [0:7] a_trace = 8'b0100_0000;

  unit #(.N(2)) next_1 (.clk(clk), .start(start), .a(a));
  unit #(.N(4)) next_3 (.clk(clk), .start(start), .a(a));

  initial begin
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("index 1: pass=%0d fail=%0d", next_1.pass, next_1.fail);
    $display("index 3: pass=%0d fail=%0d", next_3.pass, next_3.fail);
    $finish;
  end
endmodule
