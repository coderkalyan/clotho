// 14.12, 16.15: the defaults of an interface use the signals of the instance they are in.
// i1 ticks at 5, 15, 25 with its rst 1 from 12 to 17; i2 at 10, 20, 30 with its rst 1 from 17 to 22.
interface intf #(int N = 0);
  bit clk, rst, low;
  default clocking cb @(posedge clk); endclocking
  default disable iff rst;
  a1: assert property (low) else $display("instance %0d: fail at %0d", N, $time);
endinterface
module t;
  intf #(1) i1();
  intf #(2) i2();
  initial begin
    repeat (3) begin
      #5 i1.clk = 1; i2.clk = 0;
      #5 i1.clk = 0; i2.clk = 1;
    end
    #2 $finish;
  end
  initial begin
    #12 i1.rst = 1;
    #5 i1.rst = 0; i2.rst = 1;
    #5 i2.rst = 0;
  end
endmodule
